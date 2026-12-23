#include "game/council.h"

#include <SDL3/SDL.h>

#include "game/cargo.h"
#include "game/colonize.h"
#include "game/dseg.h"
#include "game/gfx.h"
#include "game/groups.h"
#include "game/hints.h"
#include "game/hud.h"
#include "game/improvements.h"
#include "game/main_program.h"
#include "game/objectives.h"
#include "game/planetinfo.h"
#include "game/research.h"
#include "game/routes.h"
#include "game/surface.h"
#include "game/system.h"
#include "platform/autopilot.h"
#include "platform/config.h"
#include "platform/menu.h"
#include "platform/touch.h"
#include "platform/video.h"

enum : int {
    WEEK = 7,        // days
    OPEN_MIN_MS = 500,  // a click meant for the game decides nothing
};
enum : int {
    P_DROID = 2, P_SATELLITE = 3, P_CARRIER = 4, P_STATION = 5, P_TRANSFER = 6, P_CONTROL = 7, P_TRADE_SHIP = 9,
    P_HYPERSPACE = 14, P_GALLEON = 15,
};
enum : int {
    K_NUCLEAR = 2, K_MINE = 4, K_DERRICK = 5, K_HOUSING = 7, K_STADIUM = 9, K_STORE = 11, K_UNIVERSITY = 13,
    K_HOSPITAL = 15, K_FARM = 16, K_SHIELD = 19, K_FOOD = 21, K_BUILDER_PLANT = 22,
    K_VEHICLE_PLANT = 23, K_MEDICINE = 24, K_STATION = 25, KINDS = 25,
};
enum : int { WHY_COLS = 48 };  // letters in a line of the page
enum : int { STAFF_PILOT, STAFF_BUILDER, STAFF_COMMANDER, STAFF_DEVELOPER };
static const int staff_of[ADVISORS] = {STAFF_DEVELOPER, STAFF_PILOT, STAFF_BUILDER, STAFF_COMMANDER};
static const int most_of[ADVISORS] = {1, 2, 4, 3};  // lines on the page
static_assert(1 + 2 + 4 + 3 < COUNCIL_MAX);  // and the routes' hauls

static Council *out;

// --- What is asked for --------------------------------------------------------------

static TProduct *product(int p) { return &ds.Research_Products[p - 1]; }
static const TBuildingType *type_of(int kind) { return &ds.Surface_BuildingTypes[kind - 1]; }
static bool hired(Advisor a) { return ds.Game_StaffHired[staff_of[a]] != 0; }

static CouncilRequest *add(Advisor a, RequestAction action, int what, int count)
{
    int n = 0;
    for (int i = 0; i < out->count; i++)
        n += out->requests[i].advisor == a;
    if (!hired(a) || n >= most_of[a])
        return nullptr;
    CouncilRequest *r = &out->requests[out->count++];
    *r = (CouncilRequest){.advisor = a, .action = action, .what = what, .count = count};
    return r;
}

static bool asked_for_any(RequestAction action)
{
    for (int i = 0; i < out->count; i++)
        if (out->requests[i].action == action)
            return true;
    return false;
}

static bool asked_for(RequestAction action, int what)
{
    for (int i = 0; i < out->count; i++)
        if (out->requests[i].action == action && out->requests[i].what == what)
            return true;
    return false;
}

// `why`, and the hint if both fit on the page's two lines.
static void with_hint(char *dst, size_t size, const char *why, const char *hint)
{
    SDL_snprintf(dst, size, "%s %s", why, hint);
    if (Hud_Lines(dst, WHY_COLS) > 2)
        SDL_strlcpy(dst, why, size);
}

// Pieces of product p that can be paid for with everything there is, at most n.
static int affordable(int p, int n)
{
    if (product(p)->Price > 0)
        n = (int)SDL_min(n, SDL_max(ds.Game_Credits, 0) / product(p)->Price);
    for (int k = 0; k < 6; k++)
        if (product(p)->Ores[k])
            n = (int)SDL_min(n, SDL_max(ds.Game_HomeStock[k], 0) / product(p)->Ores[k]);
    return n;
}

// `missing` more pieces of a product, or as many as a week makes. `owned` of
// them were there once: the first is the player's to order.
static void order(Advisor a, int p, int missing, int owned, const char *why)
{
    TProduct *pr = product(p);
    missing -= pr->Queued;
    if (pr->State != 5 || missing <= 0 || asked_for(REQUEST_ORDER, p))
        return;
    if (pr->SpaceBuilt)  // one for each Space station
        missing = SDL_min(missing, product(24)->Stock - pr->Queued);
    else if (!pr->Produced)
        return;
    int week = WEEK * 24 * ds.Game_ProductionRate / SDL_max(pr->WorkPerPiece, 1);
    int n = SDL_min(missing, SDL_max(week, 1));
    if (n <= 0)
        return;
    n = SDL_max(affordable(p, n), 1);
    CouncilRequest *r = add(a, REQUEST_ORDER, p, n);
    if (!r)
        return;
    char name[24];
    pstr_get(name, sizeof name, &pr->Name);
    SDL_snprintf(r->text, sizeof r->text, "%dx %s", n, name);
    r->credits = pr->Price * n;
    for (int k = 0; k < 6; k++)
        r->ores[k] = pr->Ores[k] * n;
    r->by_hand = owned == 0 && pr->Queued == 0;
    if (r->by_hand)
        with_hint(r->why, sizeof r->why, why, "Order the first yourself, in Info-buy.");
    else
        SDL_strlcpy(r->why, why, sizeof r->why);
}

// A colony, with its buildings by kind: standing, and being built.
typedef struct Colony {
    int16_t system, planet, moon;
    const TBody *body;
    int up[KINDS + 1], coming[KINDS + 1];
    int unpowered;
    int32_t supply;  // what the standing power plants give
    int32_t demand;  // what everything takes, the unfinished and the asked for too
    char name[40];
} Colony;

static bool on_colony(const TBuilding *b, const Colony *c)
{
    return b->System == c->system && b->Planet == c->planet && b->Moon == c->moon;
}

static void count_buildings(Colony *c)
{
    c->supply = c->body->SolarSats * 10000;
    for (int i = 0; i < ds.Game_BuildingCount; i++) {
        const TBuilding *b = &ds.Game_Buildings[i];
        if (!on_colony(b, c) || b->Kind < 1 || b->Kind > KINDS)
            continue;
        if (b->BuildLeft)
            c->coming[b->Kind]++;
        else
            c->up[b->Kind]++;
        const TBuildingType *t = type_of(b->Kind);
        c->demand += t->Energy;
        if (!b->BuildLeft && (t->Category == 1 || t->Category == 8))
            c->supply += t->Production * b->Output / 100;
        c->unpowered += !b->BuildLeft && !b->Powered && type_of(b->Kind)->Energy > 0;
    }
}

static int all_of(const Colony *c, int kind) { return c->up[kind] + c->coming[kind]; }

// The player put one up somewhere. New Earth has a few from the start (the
// game's own save of its first day), which don't count.
static bool built_before(int kind)
{
    static const int8_t at_start[KINDS + 1] = {
        [1] = 1, 3, 0, 2, 1, 1, 4, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0};
    int n = 0;
    for (int i = 0; i < ds.Game_BuildingCount; i++) {
        const TBuilding *b = &ds.Game_Buildings[i];
        const bool home = b->System == 1 && b->Planet == 5 && b->Moon == 0;
        n += b->Kind == kind && (home || PlanetInfo_BodyAt(b->System, b->Planet, b->Moon)->Owner == 1);
    }
    return n > at_start[kind];
}

static const char *type_name(int kind, char buf[24])
{
    pstr_get(buf, 24, &type_of(kind)->Name);
    for (size_t n = SDL_strlen(buf); n > 0 && buf[n - 1] == ' '; n--)
        buf[n - 1] = '\0';
    return buf;
}

// `count` more buildings of a kind on a colony, or the plant or power they
// need first. Beyond twice the supply the game switches buildings off, homes
// and hospitals too, and the people revolt: the builder stays well below it.
static void building(Colony *c, int kind, int count, const char *why)
{
    const TBuildingType *t = type_of(kind);
    if (count <= 0 || !Colonize_TypeAvailable(t)
        || !Colonize_SuitsSurface(t, (int8_t)c->body->SurfaceType)
        || ds.Game_StaffHired[STAFF_BUILDER] < (int8_t)t->NeedBuilder
        || ds.Game_BuildingCount + count > Game_BuildingLimit())
        return;
    static const int plants[2] = {K_BUILDER_PLANT, K_VEHICLE_PLANT};
    for (int i = 0; i < 2; i++)
        if (t->NeedPlant[i] && !c->up[plants[i]]) {
            char first[100], name[24];
            SDL_snprintf(first, sizeof first, "%s %s comes next.", why, type_name(kind, name));
            if (!c->coming[plants[i]])
                building(c, plants[i], 1, first);
            return;
        }
    for (int i = 0; i < out->count; i++) {
        const CouncilRequest *r = &out->requests[i];
        if (r->action == REQUEST_BUILDING && r->what == kind && r->system == c->system
            && r->planet == c->planet && r->moon == c->moon)
            return;
    }
    if (kind != K_NUCLEAR && t->Energy > 0) {
        int32_t room = (c->supply * 3 / 2 - c->demand) / t->Energy;
        if (room <= 0) {
            char first[100], name[24];
            SDL_snprintf(first, sizeof first, "%s %s needs power.", why, type_name(kind, name));
            if (!c->coming[K_NUCLEAR])
                building(c, K_NUCLEAR, 1, first);
            return;
        }
        count = SDL_min(count, room);
    }
    if (t->Cost > 0)
        count = (int)SDL_clamp(ds.Game_Credits / t->Cost, 1, count);
    CouncilRequest *r = add(BUILDER, REQUEST_BUILDING, kind, count);
    if (!r)
        return;
    r->system = c->system;
    r->planet = c->planet;
    r->moon = c->moon;
    r->credits = t->Cost * count;
    c->demand += t->Energy * count;
    r->by_hand = !built_before(kind);
    char name[24];
    SDL_snprintf(r->text, sizeof r->text, "%dx %s, %s", count, type_name(kind, name), c->name);
    if (r->by_hand)
        with_hint(r->why, sizeof r->why, why, "Build the first yourself.");
    else
        SDL_strlcpy(r->why, why, sizeof r->why);
}

// What the people miss: the numbers are Sim_ProcessBodyEvents's. What is being
// built counts, so nothing is asked for twice.
static void needs_of(Colony *c)
{
    const int32_t people = c->body->Population;
    char why[100];
    if (c->unpowered && !c->coming[K_NUCLEAR]) {
        SDL_snprintf(why, sizeof why, "%d buildings stand still without power.", c->unpowered);
        building(c, K_NUCLEAR, 1, why);
    }
    int32_t food = all_of(c, K_FOOD) * 20000 + all_of(c, K_FARM) * 8000 + 20000;
    if (people > food) {
        SDL_snprintf(why, sizeof why, "People are starving: food for %d of %d.", (int)food, (int)people);
        int kind = people - food > 8000 ? K_FOOD : K_FARM;
        building(c, kind, (int)((people - food) / (kind == K_FOOD ? 20000 : 8000)) + 1, why);
    }
    const int sick = c->body->Hazard == 0 ? 2 : 1;
    int32_t beds = all_of(c, K_HOSPITAL) * 20000 + 20000;
    if (sick * people > beds) {
        SDL_snprintf(why, sizeof why, "People are dying: hospitals for %d of %d.", (int)(beds / sick), (int)people);
        building(c, K_HOSPITAL, (int)((sick * people - beds) / 20000) + 1, why);
    }
    if (c->body->Hazard == 0 && !all_of(c, K_MEDICINE))
        building(c, K_MEDICINE, 1, "A disease spreads.");
    if (c->planet < 3 && !all_of(c, K_SHIELD)) {
        if (product(30)->State == 5)
            building(c, K_SHIELD, 1, "People are dying of radiation.");
        else {
            CouncilRequest *r = add(BUILDER, REQUEST_NOTE, K_SHIELD, 0);
            if (r) {
                SDL_snprintf(r->text, sizeof r->text, "Radiation, %s", c->name);
                SDL_strlcpy(r->why, "People are dying. Only a shield, still to be invented, will help.",
                            sizeof r->why);
            }
        }
    }
    int32_t room = all_of(c, K_HOUSING) * 7000 + 10000;
    if (people > room) {
        SDL_snprintf(why, sizeof why, "Not enough room: homes for %d of %d.", (int)room, (int)people);
        building(c, K_HOUSING, (int)((people - room) / 7000) + 1, why);
    }
    if (people > 50000 && !all_of(c, K_STADIUM))
        building(c, K_STADIUM, 1, "The people ask for a stadium, and grow angry.");
    if (people > 70000 && !all_of(c, K_UNIVERSITY))
        building(c, K_UNIVERSITY, 1, "The people demand a university, and grow angry.");
}

// --- Ore for New Earth ----------------------------------------------------------------

typedef struct Source {
    RouteStop stop;
    int32_t ore;  // what waits there that New Earth has room for
    int64_t worth;  // the same, precious ore counting more
    int routes;   // that go there, running or asked for
} Source;
enum : int { SOURCES = 128, WORTH_A_ROUTE = 1000, WORTH_A_NOTE = 5000, FOR_EACH_ROUTE = 50000 };

// Enough ore waits for one more route.
static bool open_to_route(const Source *e)
{
    return e->ore >= WORTH_A_ROUTE && e->ore >= e->routes * FOR_EACH_ROUTE;
}

static bool same_place(RouteStop a, RouteStop b)
{
    return a.System == b.System && a.Planet == b.Planet && a.Moon == b.Moon;
}

// How much an ore matters: precious before common, wanted by production before
// not.
static int rank_of(const Objectives *o, int ore)
{
    return (Objectives_OrePrecious(ore) ? 2 : 0) + (o->ore_use[ore] > 0);
}

// New Earth's room for an ore; under a tenth free doesn't count.
static bool home_has_room(int ore)
{
    const int32_t cap = Groups_PlanetStorage(1, 5, 0) * 1000;
    return ds.Game_HomeStock[ore] < cap / 10 * 9;
}

static void add_source(const Objectives *o, Source *list, int *n, int16_t s, int16_t p, int16_t m)
{
    const TBody *b = PlanetInfo_BodyAt(s, p, m);
    if (*n >= SOURCES || b->Owner != 1 || (!b->Colony && !b->Droids) || b->SurfaceType == 2
        || (s == 1 && p == 5 && m == 0))
        return;
    Source e = {.stop = {(uint8_t)s, (uint8_t)p, (uint8_t)m}};
    for (int k = 0; k < 6; k++)
        if (home_has_room(k)) {
            e.ore += SDL_max(b->Stores[k], 0);
            e.worth += (int64_t)SDL_max(b->Stores[k], 0) << (2 * rank_of(o, k));
        }
    for (int16_t i = 1; i <= ds.Game_GroupCount && i <= ROUTE_SLOTS; i++)
        for (int k = 0; Routes_Running(i) && k < Routes_Of(i)->StopCount; k++)
            e.routes += same_place(Routes_Of(i)->Stops[k], e.stop);
    list[(*n)++] = e;
}

// The player has brought ore home: New Earth has none of the last two in its
// ground. A route, or ore aboard, shows it as well.
static bool hauled_before(void)
{
    if (ds.Game_HomeStock[4] > 0 || ds.Game_HomeStock[5] > 0 || Routes_Any())
        return true;
    for (int16_t i = 1; i <= ds.Game_GroupCount; i++)
        for (int k = 0; k < 6; k++)
            if (Groups_At(0, i)->Kind == 2 && Groups_At(0, i)->Cargo[k] > 0)
                return true;
    return false;
}

// A trade group with nothing to do: on no route, at a place of the player's,
// with room and none of the player's goods aboard.
static bool idle_group(int16_t i)
{
    const TGroup *g = Groups_At(0, i);
    if (g->Kind != 2 || Routes_Running(i) || (g->Status != 1 && g->Status != 2)
        || PlanetInfo_BodyAt(g->System, g->Planet, g->Moon)->Owner != 1 || Cargo_ShipRoom(g) <= 0)
        return false;
    for (int k = 0; k < 13; k++)
        if (g->Items[k])
            return false;
    return Cargo_ItemsSpace(g) == 0;
}

// A route for idle group i: the places of one system worth most, where enough
// waits for one more, the best first.
static void route_for(int16_t i, Source *list, int n)
{
    int best = 0;
    int64_t most = 0;
    for (int s = 1; s <= 8; s++) {
        int64_t sum = 0;
        for (int k = 0; k < n; k++)
            if (list[k].stop.System == s && open_to_route(&list[k])
                && Routes_Reaches(i, (int16_t)s))
                sum += list[k].worth;
        if (sum > most) {
            most = sum;
            best = s;
        }
    }
    CouncilRequest *r = best ? add(PILOT, REQUEST_ROUTE, i, 0) : nullptr;
    if (!r)
        return;
    bool taken[SOURCES] = {};
    int32_t ore = 0;
    char where[40] = "";
    for (; r->count < ROUTE_MAX_STOPS; r->count++) {
        int top = -1;
        for (int k = 0; k < n; k++)
            if (list[k].stop.System == best && open_to_route(&list[k])
                && !taken[k] && (top < 0 || list[k].worth > list[top].worth))
                top = k;
        if (top < 0)
            break;
        if (r->count == 0)
            PlanetInfo_GetBodyName(where, sizeof where, list[top].stop.System, list[top].stop.Planet,
                                   list[top].stop.Moon);
        taken[top] = true;
        ore += list[top].ore;
        r->stops[r->count] = list[top].stop;
        list[top].routes++;
    }
    char name[24];
    pstr_get(name, sizeof name, &Groups_At(0, i)->Name);
    for (size_t c = SDL_strlen(name); c > 0 && name[c - 1] == ' '; c--)
        name[c - 1] = '\0';
    if (r->count > 1)
        SDL_snprintf(r->text, sizeof r->text, "%s: ore from %s +%d", name, where, r->count - 1);
    else
        SDL_snprintf(r->text, sizeof r->text, "%s: ore from %s", name, where);
    r->by_hand = !hauled_before();
    r->approved = !r->by_hand;
    if (r->by_hand)
        SDL_snprintf(r->why, sizeof r->why, "%d t wait. The first haul is yours: load, and unload at New Earth.",
                     (int)ore);
    else
        SDL_snprintf(r->why, sizeof r->why, "%d t wait. The group will go round until you end its route.",
                     (int)ore);
}

static void hauling(const Objectives *o)
{
    static Source list[SOURCES];
    int n = 0;
    for (int16_t s = 1; s <= 8; s++)
        for (int16_t p = 1; ds.Galaxy_SystemStatus[s - 1] == 1 && p <= ds.Galaxy_PlanetCount[s - 1]; p++) {
            add_source(o, list, &n, s, p, 0);
            const int moons = *(const uint8_t *)(ds.Galaxy_MoonLists[s - 1] + (p - 1));
            for (int16_t m = 1; m <= moons; m++)
                add_source(o, list, &n, s, p, m);
        }
    for (int16_t i = 1; improvements.trade_routes && i <= ds.Game_GroupCount && i <= ROUTE_SLOTS; i++)
        if (idle_group(i))
            route_for(i, list, n);
    const Source *top = nullptr;
    for (int k = 0; k < n; k++)
        if (open_to_route(&list[k]) && list[k].ore >= WORTH_A_NOTE && (!top || list[k].ore > top->ore))
            top = &list[k];
    if (!top || asked_for_any(REQUEST_ROUTE))
        return;
    // More ships for it, as many again as a week builds.
    const int ship = product(P_TRADE_SHIP)->State == 5 ? P_TRADE_SHIP : P_TRANSFER;
    int owned = product(ship)->Stock;
    for (int16_t i = 1; i <= ds.Game_GroupCount; i++)
        if (Groups_At(0, i)->Kind == 2)
            owned += Groups_At(0, i)->Units[0][ship == P_TRADE_SHIP].Count;
    if (product(ship)->Stock < 5)
        order(PILOT, ship, 5, owned, "Ore waits, and no trade group is free to fetch it.");
    CouncilRequest *r = add(PILOT, REQUEST_NOTE, 0, 0);
    if (!r)
        return;
    char where[40];
    PlanetInfo_GetBodyName(where, sizeof where, top->stop.System, top->stop.Planet, top->stop.Moon);
    SDL_snprintf(r->text, sizeof r->text, "%d t of ore wait on %s", (int)top->ore, where);
    SDL_strlcpy(r->why, improvements.trade_routes ? "No trade group is free for it. A new one could fetch it."
                                                  : "Send a trade group for it.",
                sizeof r->why);
}

void Council_Load(TGroup *g, const Route *route)
{
    static Objectives o;
    Objectives_Compute(&o);
    TBody *b = PlanetInfo_BodyAt(g->System, g->Planet, g->Moon);
    const int32_t cap = Groups_PlanetStorage(1, 5, 0) * 900;  // a tenth stays free
    bool done[6] = {};
    for (int turn = 0; turn < 6; turn++) {
        int k = -1;
        for (int i = 0; i < 6; i++) {
            if (done[i])
                continue;
            int better = k < 0 ? 1 : rank_of(&o, i) - rank_of(&o, k);
            if (better > 0 || (better == 0 && ds.Game_HomeStock[i] + g->Cargo[i]
                                                  < ds.Game_HomeStock[k] + g->Cargo[k]))
                k = i;
        }
        done[k] = true;
        int32_t room = Cargo_ShipRoom(g);
        for (int i = 0; i < 6 && !Objectives_OrePrecious(k); i++) {
            int32_t later = 0;  // precious ore of the stops to come
            for (int stop = route->Next; Objectives_OrePrecious(i) && stop < route->StopCount; stop++) {
                const RouteStop *s = &route->Stops[stop];
                later += SDL_max(PlanetInfo_BodyAt(s->System, s->Planet, s->Moon)->Stores[i], 0);
            }
            room -= SDL_clamp(cap - ds.Game_HomeStock[i] - g->Cargo[i], 0, later);
        }
        int32_t amount = SDL_min(b->Stores[k], cap - ds.Game_HomeStock[k] - g->Cargo[k]);
        amount = SDL_min(amount, room);
        if (amount <= 0)
            continue;
        g->Cargo[k] += amount;
        b->Stores[k] -= amount;
    }
}

// The hauls of each route since the last report: a line each, or one for all
// of them where the page is full.
static void report_hauls(void)
{
    int routes = 0, hauls = 0;
    for (int16_t i = 1; i <= ds.Game_GroupCount && i <= ROUTE_SLOTS; i++)
        if (Routes_Running(i)) {
            routes++;
            hauls += Routes_Hauls(i);
        }
    const int lines = COUNCIL_MAX - out->count;
    if (routes == 0 || lines <= 0)
        return;
    const bool each = routes <= lines;
    char all[128] = "";
    for (int16_t i = 1; i <= ds.Game_GroupCount && i <= ROUTE_SLOTS; i++) {
        if (!Routes_Running(i))
            continue;
        const Route *route = Routes_Of(i);
        const int n = Routes_Hauls(i);
        char name[24], where[40];
        pstr_get(name, sizeof name, &Groups_At(0, i)->Name);
        for (size_t c = SDL_strlen(name); c > 0 && name[c - 1] == ' '; c--)
            name[c - 1] = '\0';
        if (!each) {
            char one[40];
            SDL_snprintf(one, sizeof one, "%s%s %d", all[0] ? ", " : "", name, n);
            SDL_strlcat(all, one, sizeof all);
            continue;
        }
        CouncilRequest *r = &out->requests[out->count++];
        *r = (CouncilRequest){.advisor = PILOT, .action = REQUEST_REPORT, .what = i, .count = n};
        SDL_snprintf(r->text, sizeof r->text, "%s: %d %s", name, n, n == 1 ? "haul" : "hauls");
        SDL_strlcpy(r->why, "Since the last report, from ", sizeof r->why);
        for (int k = 0; k < route->StopCount; k++) {
            char longer[128];
            PlanetInfo_GetBodyName(where, sizeof where, route->Stops[k].System, route->Stops[k].Planet,
                                   route->Stops[k].Moon);
            SDL_snprintf(longer, sizeof longer, "%s%s%s", r->why, k ? ", " : "", where);
            if (Hud_Lines(longer, WHY_COLS) <= 2)
                SDL_strlcpy(r->why, longer, sizeof r->why);
        }
    }
    if (each)
        return;
    CouncilRequest *r = &out->requests[out->count++];
    *r = (CouncilRequest){.advisor = PILOT, .action = REQUEST_REPORT, .count = hauls};
    SDL_snprintf(r->text, sizeof r->text, "%d routes: %d hauls", routes, hauls);
    SDL_strlcpy(r->why, all, sizeof r->why);
    for (size_t n = SDL_strlen(r->why); Hud_Lines(r->why, WHY_COLS) > 2; n--)
        r->why[n - 1] = '\0';
}

// A group on a route is full of what New Earth can't store.
static bool haulers_stuck(void)
{
    for (int16_t i = 1; i <= ds.Game_GroupCount && i <= ROUTE_SLOTS; i++) {
        const TGroup *g = Groups_At(0, i);
        int32_t stuck = 0;
        for (int k = 0; k < 6; k++)
            if (!home_has_room(k))
                stuck += g->Cargo[k];
        if (Routes_Running(i) && stuck > Cargo_ShipCapacity(g) / 2)
            return true;
    }
    return false;
}

// More of the ore that runs short: mines where a colony of the player's has it,
// else a Miner station for a world that has. Which one, unless the player's
// satellites have shown it, is the hint's to tell.
static void expansion(const Objectives *o, Colony *list, int n)
{
    const OreShortage *w = &o->ore;
    char ore[16], where[40] = "", why[100];
    if (w->remedy != ORE_MINE && w->remedy != ORE_FIND)
        return;
    Objectives_OreName(w->ore, ore);
    if (w->remedy == ORE_MINE) {
        const int kind = w->ore == 0 ? K_DERRICK : K_MINE;
        for (int i = 0; i < n; i++)
            if (list[i].system == w->system && list[i].planet == w->planet && list[i].moon == w->moon) {
                SDL_snprintf(why, sizeof why, "%s runs short, and %s has it.", ore, list[i].name);
                building(&list[i], kind, SDL_min((kind == K_MINE ? 9 : 20) - all_of(&list[i], kind), 3), why);
            }
        return;
    }
    if (!w->planet)
        return;
    PlanetInfo_GetBodyName(where, sizeof where, w->system, w->planet, w->moon);
    const bool seen = PlanetInfo_BodyAt(w->system, w->planet, w->moon)->InfoLevel >= 10;
    if (!seen)
        SDL_strlcpy(where, "the world in the Hint", sizeof where);
    if (product(P_STATION)->Stock > 0) {
        CouncilRequest *r = add(BUILDER, REQUEST_NOTE, P_STATION, 0);
        if (r) {
            SDL_strlcpy(r->text, "A Miner station is ready", sizeof r->text);
            SDL_snprintf(r->why, sizeof r->why, "%s runs short. A trade group can take it to %s.", ore, where);
        }
        return;
    }
    SDL_snprintf(why, sizeof why, "%s runs short. It could mine %s.", ore, where);
    // The first one, placed, gave the developer the Control Centre.
    order(BUILDER, P_STATION, 1, product(P_CONTROL)->State != 0, why);
}

// Every colony, New Earth first.
static void colonies(const Objectives *o)
{
    static Colony list[32];
    int n = 0;
    int mines = 0, droids = 0;
    for (int i = 1; i <= ds.Game_PlanetForceCount && n < (int)SDL_arraysize(list); i++) {
        const TGroup *g = Groups_At(1, (int16_t)i);
        Colony *c = &list[n];
        *c = (Colony){.system = g->System, .planet = g->Planet, .moon = g->Moon};
        c->body = PlanetInfo_BodyAt(c->system, c->planet, c->moon);
        if (c->body->Owner != 1 || !c->body->Colony)
            continue;
        PlanetInfo_GetBodyName(c->name, sizeof c->name, c->system, c->planet, c->moon);
        count_buildings(c);
        n++;
        mines += c->up[K_MINE] + c->up[K_STATION];
        droids += c->body->Droids;
        if (c->system == 1 && c->planet == 5 && c->moon == 0)
            continue;
        droids += g->Items[12];
    }
    for (int i = 0; i < n; i++)
        needs_of(&list[i]);
    for (int i = 0; i < n; i++)
        if (list[i].system == 1 && list[i].planet == 5 && list[i].moon == 0 && haulers_stuck()
            && !list[i].coming[K_STORE])
            building(&list[i], K_STORE, 1, "New Earth's stores are full: trade groups can't unload.");
    if (mines > droids + product(P_DROID)->Stock)
        order(BUILDER, P_DROID, mines - droids - product(P_DROID)->Stock,
              droids + product(P_DROID)->Stock - 1,
              "Mines stand idle. Assign the droids there when they are done.");
    expansion(o, list, n);
    // What the objectives want on New Earth.
    for (int i = 0; i < o->count; i++)
        for (int k = 0; o->subs[i].open && k < o->subs[i].count; k++) {
            const ObjectiveStep *s = &o->subs[i].steps[k];
            for (int j = 0; s->building && j < n; j++) {
                Colony *c = &list[j];
                if (c->system != 1 || c->planet != 5 || c->moon != 0)
                    continue;
                if (Objectives_StepDone(s) || (s->building == K_MINE && !c->body->Mineable)
                    || (s->building == K_DERRICK && c->body->Deposits[0] < 10))
                    continue;
                char why[100];
                SDL_snprintf(why, sizeof why, "New Earth has %d of the %d it needs.", s->have, s->need);
                building(c, s->building, SDL_min(s->need - s->have - c->coming[s->building], 3), why);
            }
        }
}

// Ships and weapons the open objectives want, those of the one at hand first.
static void orders(const Objectives *o)
{
    for (int i = -1; i < o->count; i++) {
        const Subchapter *sub = i < 0 ? o->current < 0 ? nullptr : &o->subs[o->current] : &o->subs[i];
        for (int k = 0; sub && sub->open && k < sub->count; k++) {
            const ObjectiveStep *s = &sub->steps[k];
            if (!s->product || s->percent || Objectives_StepDone(s))
                continue;
            bool ships = (s->product >= P_SATELLITE && s->product <= P_TRANSFER)
                         || s->product == P_TRADE_SHIP || s->product == P_GALLEON;
            char why[100];
            SDL_snprintf(why, sizeof why, "We have %d of %d.", s->have, s->need);
            if (!ships && o->timer_count)
                SDL_snprintf(why, sizeof why, "We have %d of %d. %s in %d days.", s->have, s->need,
                             o->timers[0].text, o->timers[0].hours / 24);
            order(ships ? PILOT : COMMANDER, s->product, s->need - s->have, s->have, why);
        }
    }
}

static bool objective_research(const Objectives *o, int p)
{
    for (int i = 0; i < o->count; i++)
        for (int k = 0; o->subs[i].open && k < o->subs[i].count; k++)
            if (o->subs[i].steps[k].percent && o->subs[i].steps[k].product == p)
                return true;
    return false;
}

static void research(const Objectives *o)
{
    const int now = ds.Game_CurResearch;
    const bool stuck = now > 0 && !Research_ProgressVisible((int16_t)now);
    if (now > 0 && !stuck)
        return;
    int best = 0;
    int32_t least = 0;
    bool begun = now > 0;  // by the player, once
    for (int p = 1; p <= 35; p++) {
        const TProduct *pr = product(p);
        begun |= pr->DevTime && pr->Progress < 10000;
        if ((pr->State != 1 && pr->State != 3) || (p == P_HYPERSPACE && !ds.Intel_Invention14Revealed))
            continue;
        int shortfall = Research_SkillShortfall((int16_t)p);
        if (stuck && shortfall)
            continue;
        int32_t rank = shortfall * 100000 + (objective_research(o, p) ? 0 : 50000) + pr->DevTime;
        if (!best || rank < least) {
            best = p;
            least = rank;
        }
    }
    char name[24];
    CouncilRequest *r = best ? add(DEVELOPER, REQUEST_RESEARCH, best, 1)
                        : stuck ? add(DEVELOPER, REQUEST_NOTE, now, 0) : nullptr;
    if (!r)
        return;
    pstr_get(name, sizeof name, &product(r->what)->Name);
    if (r->action == REQUEST_NOTE) {
        SDL_snprintf(r->text, sizeof r->text, "%s is stuck", name);
        SDL_strlcpy(r->why, "I have to learn more. Send me on a course at the university.", sizeof r->why);
        return;
    }
    SDL_snprintf(r->text, sizeof r->text, "Research %s", name);
    r->by_hand = !begun;
    r->approved = begun;
    SDL_strlcpy(r->why, !begun ? "I have nothing to do. The first research is yours to start, in Research-design."
                        : Research_SkillShortfall((int16_t)best) ? "I will need a course on the way."
                        : stuck ? "I can't get on with the other one." : "I have nothing to do.",
                sizeof r->why);
}

void Council_Compute(Council *c)
{
    static Objectives o;
    out = c;
    *c = (Council){};
    Objectives_Compute(&o);
    research(&o);
    hauling(&o);
    orders(&o);
    colonies(&o);
    report_hauls();
    // By advisor, each one's in the order asked.
    static Council sorted;
    sorted.count = 0;
    for (int a = 0; a < ADVISORS; a++)
        for (int i = 0; i < c->count; i++)
            if (c->requests[i].advisor == a)
                sorted.requests[sorted.count++] = c->requests[i];
    *c = sorted;
}

// --- Deciding -------------------------------------------------------------------------

static int32_t cost(const CouncilRequest *r, int resource)
{
    return resource == 0 ? r->credits : r->ores[resource - 1];
}

int32_t Council_Left(const Council *c, int resource)
{
    int32_t left = resource == 0 ? ds.Game_Credits : ds.Game_HomeStock[resource - 1];
    for (int i = 0; i < c->count; i++)
        if (c->requests[i].approved)
            left -= cost(&c->requests[i], resource);
    return left;
}

// The resource request r lacks beside the approved ones; -1 none.
static int lacks(const Council *c, const CouncilRequest *r)
{
    for (int k = 0; !r->approved && k <= 6; k++)
        if (cost(r, k) > 0 && cost(r, k) > Council_Left(c, k))
            return k;
    return -1;
}

static bool can_approve(const Council *c, const CouncilRequest *r)
{
    return !r->by_hand && r->action < REQUEST_REPORT && lacks(c, r) < 0;
}

bool Council_Toggle(Council *c, int i)
{
    CouncilRequest *r = &c->requests[i];
    if (!can_approve(c, r))
        return false;
    r->approved = !r->approved;
    return true;
}

// As a click on the research screen does.
static void start_research(int p)
{
    TProduct *pr = product(p);
    if (pr->State != 1 && pr->State != 3)
        return;
    if (ds.Game_CurResearch != 0) {
        TProduct *old = product(ds.Game_CurResearch);
        old->State = old->State == 2 ? 1 : 3;
    }
    pr->State++;
    ds.Game_CurResearch = (int16_t)p;
    ds.Research_ProgressFrame = 0;
}

// As START ROUTE does, on a route of these stops only.
static void start_route(const CouncilRequest *r)
{
    const int16_t group = (int16_t)r->what;
    Routes_Stop(group);
    while (Routes_Of(group)->StopCount)
        Routes_RemoveStop(group, 1);
    for (int i = 0; i < r->count; i++)
        Routes_AddStop(group, i, r->stops[i].System, r->stops[i].Planet, r->stops[i].Moon);
    Routes_Start(group);
}

// As the shop's quantity editor does.
static void place_order(const CouncilRequest *r)
{
    TProduct *p = product(r->what);
    if (p->WorkLeft == 0)
        p->WorkLeft = p->WorkPerPiece;
    p->Queued += (uint16_t)r->count;
    ds.Game_Credits -= r->credits;
    for (int k = 0; k < 6; k++)
        ds.Game_HomeStock[k] -= r->ores[k];
}

// The building waits for its place on the map, which the game finds when the
// surface is shown next, as for a new colony's first buildings.
static void put_up(const CouncilRequest *r)
{
    for (int i = 0; i < r->count; i++) {
        int16_t before = ds.Game_BuildingCount;
        Surface_AutoPlaceBuilding((int16_t)r->what, r->system, r->planet, r->moon);
        if (ds.Game_BuildingCount == before)
            return;
        ds.Game_Credits -= type_of(r->what)->Cost;
        if (r->what == K_HOUSING)
            PlanetInfo_BodyAt(r->system, r->planet, r->moon)->Population += 800 + System_Random(500);
    }
}

void Council_Carry(const Council *c)
{
    for (int i = 0; i < c->count; i++) {
        const CouncilRequest *r = &c->requests[i];
        if (!r->approved)
            continue;
        if (r->action == REQUEST_RESEARCH)
            start_research(r->what);
        else if (r->action == REQUEST_ROUTE)
            start_route(r);
        else if (r->action == REQUEST_ORDER)
            place_order(r);
        else if (r->action == REQUEST_BUILDING)
            put_up(r);
    }
}

// --- The page ---------------------------------------------------------------------------

enum : int {
    PAGE_W = 304,
    PAGE_X = (VID_WIDTH - PAGE_W) / 2,
    LEFT = PAGE_X + 8,
    RIGHT = PAGE_X + PAGE_W - 8,
    ROW_H = 11,
    TICK_X = LEFT + 60,
    TEXT_X = TICK_X + 12,
    HEAD_H = HUD_BAR_H + 6 + HUD_LINE + 4,  // the title and the credits
    WHY_H = 2 * HUD_LINE + 3,
    BUTTON_W = 84,
    BUTTON_H = 15,
};

static_assert(WHY_COLS == (RIGHT - LEFT) / HUD_CHAR);

static Council page;
static int chosen;  // the request that is explained

static int page_height(void) { return HEAD_H + page.count * ROW_H + WHY_H + BUTTON_H + 8; }
static int page_top(void) { return (VID_HEIGHT - page_height()) / 2; }
static int buttons_y(void) { return page_top() + page_height() - BUTTON_H - 6; }

// 1234567 as "1,234,567".
static const char *number(int32_t v, char buf[16])
{
    char digits[16];
    SDL_snprintf(digits, sizeof digits, "%d", (int)SDL_abs(v));
    int n = (int)SDL_strlen(digits), k = 0;
    if (v < 0)
        buf[k++] = '-';
    for (int i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0)
            buf[k++] = ',';
        buf[k++] = digits[i];
    }
    buf[k] = '\0';
    return buf;
}

static void draw_button(int x, const char *text, Color c)
{
    Hud_Box(x, buttons_y(), BUTTON_W, BUTTON_H);
    Hud_TextCentered(x + BUTTON_W / 2, buttons_y() + 4, text, c);
}

static void draw_page(SDL_Renderer *r)
{
    static const char *const who[ADVISORS] = {"Developer", "Pilot", "Builder", "Commander"};
    Hud_Clear();
    Hud_Light = 255;
    const int top = page_top();
    char buf[64], a[16], b[16];
    Hud_TitleBar(PAGE_X, top, PAGE_W, "THE WEEKLY COUNCIL");
    Hud_Box(PAGE_X, top + HUD_BAR_H, PAGE_W, page_height() - HUD_BAR_H);
    int y = top + HUD_BAR_H + 6;
    const int32_t left = Council_Left(&page, 0);
    SDL_snprintf(buf, sizeof buf, "Credits %s", number(ds.Game_Credits, a));
    Hud_Text(LEFT, y, buf, YELLOW);
    SDL_snprintf(buf, sizeof buf, "left %s", number(left, b));
    Hud_TextRight(RIGHT, y, buf, left < ds.Game_Credits / 10 ? RED : YELLOW);
    y = top + HEAD_H;
    for (int i = 0; i < page.count; i++, y += ROW_H) {
        const CouncilRequest *q = &page.requests[i];
        if (i == chosen)
            Hud_Fill(TICK_X - 3, y - 2, RIGHT - TICK_X + 5, ROW_H, TRACK);
        if (i == 0 || q->advisor != q[-1].advisor)
            Hud_Text(LEFT, y, who[q->advisor], YELLOW);
        const bool ours = !q->by_hand && q->action < REQUEST_REPORT;
        const bool can = ours && lacks(&page, q) < 0;
        if (ours) {
            Hud_Fill(TICK_X, y, 7, 7, can ? BLUE : GREY);
            Hud_Fill(TICK_X + 1, y + 1, 5, 5, BLACK);
            if (q->approved)
                Hud_Tick(TICK_X, y, GREEN);
        }
        Hud_Text(TEXT_X, y, q->text, q->approved ? WHITE : can ? BLUE : ours ? GREY : TEAL);
        if (q->by_hand)
            Hud_TextRight(RIGHT, y, "by hand", TEAL);
        else if (q->credits)
            Hud_TextRight(RIGHT, y, number(q->credits, a), can ? YELLOW : GREY);
    }
    const CouncilRequest *q = &page.requests[chosen];
    y += 2;
    int short_of = lacks(&page, q);
    if (!q->by_hand && short_of >= 0) {
        char ore[16] = "credits";
        if (short_of > 0)
            pstr_get(ore, sizeof ore, &ds.Names_Ores[short_of - 1]);
        SDL_snprintf(buf, sizeof buf, "Not enough %s: %s, and %s left.", ore,
                     number(cost(q, short_of), a), number(Council_Left(&page, short_of), b));
        Hud_Wrapped(LEFT, y, buf, WHY_COLS, RED);
    } else {
        Hud_Wrapped(LEFT, y, q->why, WHY_COLS, TEAL);
    }
    draw_button(LEFT, "Approve", GREEN);
    draw_button(RIGHT - BUTTON_W, "Not now", GREY);
    if (config.council_note) {  // the first time
        SDL_snprintf(buf, sizeof buf, "(%s)", menu_opened_by());
        Hud_TextCentered(PAGE_X + PAGE_W / 2, buttons_y() - 1, "Turn off: port menu", GREY);
        Hud_TextCentered(PAGE_X + PAGE_W / 2, buttons_y() + HUD_LINE, buf, GREY);
    }
    Hud_Present(r, 130);
}

// The answer: carry out what is approved?
static bool hold_council(void)
{
    chosen = 0;
    bool open = true, approve = false;
    Hud_OpenWindow(draw_page);
    const uint64_t opened = SDL_GetTicks();
    while (open) {
        SDL_Event e;
        while (open && touch_poll_event(&e)) {
            float x, y;
            SDL_Keycode key;
            open = Hud_WindowEvent(&e, &x, &y, &key) && key != SDLK_ESCAPE;
            if (!open)
                break;
            if (SDL_GetTicks() - opened < OPEN_MIN_MS)
                continue;
            int row = -1;
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER)
                approve = true;
            else if (key == SDLK_SPACE)
                row = chosen;
            else if (key == SDLK_UP)
                chosen = SDL_max(chosen - 1, 0);
            else if (key == SDLK_DOWN)
                chosen = SDL_min(chosen + 1, page.count - 1);
            const float list = (float)(page_top() + HEAD_H - 2);
            if (x >= LEFT && x < RIGHT && y >= list && y < list + (float)(page.count * ROW_H)) {
                row = (int)(y - list) / ROW_H;
            } else if (y >= (float)(buttons_y() - 2) && y < (float)(buttons_y() + BUTTON_H + 4)) {
                if (x >= LEFT && x < LEFT + BUTTON_W)
                    approve = true;
                else if (x >= RIGHT - BUTTON_W && x < RIGHT)
                    open = false;
            }
            if (row >= 0) {
                chosen = row;
                Council_Toggle(&page, row);
            }
            open = open && !approve;
        }
        Hud_ShowWindow();
    }
    Hud_CloseWindow();
    if (config.council_note) {
        config.council_note = false;
        config_save();
    }
    return approve;
}

// --- When ---------------------------------------------------------------------------------

static int32_t held;  // the week of the last one; -1: the game was just loaded

static int32_t week_now(void)
{
    return ((ds.Game_Year * 12 + ds.Game_Month) * 30 + ds.Game_Day) / WEEK;
}

bool Council_TakesComplaints(void)
{
    return improvements.council && hired(BUILDER);
}

// Did the last council say this too?
static bool told(const Council *before, const CouncilRequest *r)
{
    for (int i = 0; i < before->count; i++) {
        const CouncilRequest *b = &before->requests[i];
        if (b->advisor == r->advisor && b->action == r->action && b->what == r->what
            && b->system == r->system && b->planet == r->planet && b->moon == r->moon)
            return true;
    }
    return false;
}

void Council_Reset(void)
{
    held = -1;
    page.count = 0;
}

int Council_HoursLeft(void)
{
    bool any = false;
    for (Advisor a = 0; a < ADVISORS; a++)
        any |= hired(a);
    if (!improvements.council || !any)
        return -1;
    if (held >= 0 && week_now() > held)
        return 0;
    const int32_t days = (ds.Game_Year * 12 + ds.Game_Month) * 30 + ds.Game_Day;
    return (WEEK - days % WEEK) * 24 - ds.Game_Hour;
}

void Council_Frame(void)
{
    if (!improvements.council || autopilot_active())
        return;
    if (held < 0 || week_now() < held)
        held = week_now();
    if (week_now() == held || ds.Game_CurrentScreen != 1 || ds.Game_ScreenSwitch
        || !ds.Game_ClockRunning || ds.Mouse_Buttons != 0 || Hints_WindowPending()
        || Hud_PictureLight() < 255)
        return;
    held = week_now();
    static Council before;
    before = page;
    Council_Compute(&page);
    // The page opens for a decision, for news, and before the pilot takes a
    // group; research that is approved unless unticked starts without it.
    bool open = false, any = false;
    for (int i = 0; i < page.count; i++) {
        const CouncilRequest *r = &page.requests[i];
        any |= r->approved;
        if (r->action == REQUEST_REPORT)
            continue;  // told with the rest; until then the hauls add up
        if (r->action == REQUEST_ROUTE)
            open |= r->approved || !told(&before, r);
        else if (!r->approved)
            open |= can_approve(&page, r) || !told(&before, r);
    }
    const bool carry = open ? hold_council() : any;
    for (int16_t i = 1; open && i <= ROUTE_SLOTS; i++)
        Routes_HaulsReported(i);
    if (!carry)
        return;
    Council_Carry(&page);
    Gfx_DrawCredits();
    if (!open)
        Gfx_DrawStatusText(page.requests[0].text);
}
