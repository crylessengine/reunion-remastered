// council: the staff's weekly requests (game/council.h): what they ask for,
// that asking changes nothing in the game, that the credits and ores are
// shared, that the first of a kind is the player's, and that what is approved
// costs and does the same as by hand.
#include <SDL3/SDL.h>
#include <stdio.h>

#include "game/council.h"
#include "game/dseg.h"
#include "game/groups.h"
#include "game/improvements.h"
#include "game/main_program.h"
#include "game/message.h"
#include "game/planetinfo.h"
#include "game/routes.h"
#include "game/saveload.h"
#include "game/sim.h"
#include "game/system.h"
#include "platform/fs.h"
#include "platform/video.h"

static bool ok = true;
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); ok = false; } } while (0)

enum : int { HUNTER = 10, LASER = 11, FOOD = 21, BUILDING = 7, HOSPITAL = 15, STADIUM = 9 };

static Council c;

static void reset(void)
{
    dseg_clear();
    vid_clear();
    dseg_init();
    system_init();
    Game_InitGameData();
    Message_Init();
    Groups_InitPlanetForce();
    SaveLoad_LoadInit();
    ds.Game_StoryStage = 1;
    ds.Game_Year = 2927;
    ds.Game_Month = 8;
    ds.Game_Day = 13;
    ds.Game_CurrentScreen = 1;
    ds.Game_ScreenSwitch = 0;
    ds.Game_Credits = 500000;
    ds.Game_ProductionRate = 10;
    ds.Intel_Race2Timer3 = 6200;
    for (int k = 0; k < 6; k++)
        ds.Game_HomeStock[k] = 100000;
}

static void hire(int kind, int who)
{
    ds.Game_StaffHired[kind] = (uint16_t)who;
    ds.Game_StaffExp[kind] = 10;
}

static void compute(void)
{
    static DSeg before;
    SDL_memcpy(&before, &ds, sizeof ds);
    Council_Compute(&c);
    CHECK(SDL_memcmp(&before, &ds, sizeof ds) == 0);
}

static int find(RequestAction action, int what)
{
    for (int i = 0; i < c.count; i++)
        if (c.requests[i].action == action && c.requests[i].what == what)
            return i;
    return -1;
}

static void test_developer(void)
{
    reset();
    compute();
    CHECK(c.count == 0);  // nobody is hired
    hire(3, 2);
    compute();
    // The first research is the player's.
    CHECK(c.count == 1 && c.requests[0].by_hand && !c.requests[0].approved && !Council_Toggle(&c, 0));
    ds.Research_Products[2].State = 5;
    ds.Research_Products[2].Progress = 0;
    compute();
    int i = find(REQUEST_RESEARCH, 2);
    CHECK(i >= 0 && c.requests[i].approved && !c.requests[i].by_hand);
    Council_Carry(&c);
    CHECK(ds.Game_CurResearch == 2 && ds.Research_Products[1].State == 4);
    ds.Research_Products[1].Progress = 9900;
    compute();
    CHECK(find(REQUEST_RESEARCH, 2) < 0);  // at work
}

// The Morgruls' first attack: Hunters and their weapons.
static void war(void)
{
    reset();
    ds.Game_StoryStage = 2;
    ds.Intel_MorgrulAttack1Timer = 480;
    ds.Research_Products[HUNTER - 1].State = ds.Research_Products[LASER - 1].State = 5;
    hire(2, 2);
}

static void test_commander(void)
{
    war();
    compute();
    int i = find(REQUEST_ORDER, HUNTER);
    CHECK(i >= 0 && c.requests[i].by_hand && !Council_Toggle(&c, i));
    ds.Research_Products[HUNTER - 1].Stock = 1;
    ds.Research_Products[LASER - 1].Stock = 1;
    compute();
    i = find(REQUEST_ORDER, HUNTER);
    int l = find(REQUEST_ORDER, LASER);
    CHECK(i >= 0 && l >= 0 && !c.requests[i].approved && c.requests[i].count == 8);  // a week's work
    CHECK(SDL_strstr(c.requests[i].why, "1 of 20") && SDL_strstr(c.requests[i].why, "20 days"));
    CHECK(Council_Toggle(&c, i) && Council_Left(&c, 0) == 500000 - 8 * 5700);
    Council_Carry(&c);
    CHECK(ds.Game_Credits == 500000 - 8 * 5700 && ds.Research_Products[HUNTER - 1].Queued == 8);
    CHECK(ds.Research_Products[HUNTER - 1].WorkLeft == 200 && ds.Game_HomeStock[1] == 100000 - 8 * 1875);
    CHECK(ds.Research_Products[LASER - 1].Queued == 0);

    // Credits for one of the two only.
    war();
    ds.Research_Products[HUNTER - 1].Stock = ds.Research_Products[LASER - 1].Stock = 1;
    ds.Game_Credits = 6000;
    compute();
    i = find(REQUEST_ORDER, HUNTER);
    l = find(REQUEST_ORDER, LASER);
    CHECK(c.requests[i].count == 1 && Council_Toggle(&c, i) && !Council_Toggle(&c, l));
    CHECK(Council_Toggle(&c, i) && Council_Toggle(&c, l) && !Council_Toggle(&c, i));
    // Nor without the ore.
    ds.Game_Credits = 500000;
    ds.Game_HomeStock[4] = 77;
    compute();
    i = find(REQUEST_ORDER, HUNTER);
    CHECK(i >= 0 && !Council_Toggle(&c, i));
}

static void test_builder(void)
{
    reset();
    hire(1, 2);
    TBody *home = PlanetInfo_BodyAt(1, 5, 0);
    home->Population = 49000;  // food for 48,000, homes for 38,000, beds for 40,000
    compute();
    int food = find(REQUEST_BUILDING, 16), room = find(REQUEST_BUILDING, BUILDING);
    int beds = find(REQUEST_BUILDING, HOSPITAL);
    CHECK(food >= 0 && room >= 0 && beds >= 0);
    CHECK(c.requests[room].by_hand && c.requests[room].count == 2);  // four stood there at the start
    CHECK(SDL_strstr(c.requests[food].why, "starving") != nullptr);
    // One more of each by hand, and the builder takes over.
    ds.Game_Buildings[ds.Game_BuildingCount] = ds.Game_Buildings[0];
    ds.Game_Buildings[ds.Game_BuildingCount].Kind = BUILDING;
    ds.Game_Buildings[ds.Game_BuildingCount++].BuildLeft = 50;
    compute();
    room = find(REQUEST_BUILDING, BUILDING);
    CHECK(room >= 0 && !c.requests[room].by_hand && c.requests[room].count == 1);
    CHECK(Council_Toggle(&c, room));
    int before = ds.Game_BuildingCount;
    Council_Carry(&c);
    CHECK(ds.Game_BuildingCount == before + 1 && ds.Game_Credits == 495000);
    CHECK(ds.Game_Buildings[before].Kind == BUILDING && ds.Game_Buildings[before].X == 0xFF);
    // The Stadium needs a Vehicle plant first.
    home->Population = 51000;
    ds.Game_BuildingCount = 0;
    compute();
    CHECK(find(REQUEST_BUILDING, STADIUM) < 0);
}

// Without power for them, new buildings would switch the homes off.
static void test_power(void)
{
    reset();
    hire(1, 2);
    PlanetInfo_BodyAt(1, 5, 0)->Population = 49000;
    int kept = 0;
    for (int i = 0; i < ds.Game_BuildingCount; i++)  // one Nuclear Gen. of three
        if (ds.Game_Buildings[i].Kind != 2 || kept == 0) {
            kept += ds.Game_Buildings[i].Kind == 2;
        } else {
            ds.Game_Buildings[i].Output = 0;
        }
    compute();
    int buildings = 0;
    for (int i = 0; i < c.count; i++)
        buildings += c.requests[i].action == REQUEST_BUILDING;
    CHECK(find(REQUEST_BUILDING, 2) >= 0 && buildings == 1);
}

// An idle trade group gets a route to the places where ore waits.
static void test_pilot(void)
{
    reset();
    improvements = (Improvements){.trade_routes = true, .council = true};
    Routes_Reset();
    hire(0, 1);
    Groups_At(1, 1)->Storage = 200;
    for (int k = 0; k < 6; k++)
        ds.Game_HomeStock[k] = 0;
    for (int16_t m = 1; m <= 3; m++) {
        TBody *b = m == 1 ? PlanetInfo_BodyAt(1, 5, 1) : PlanetInfo_BodyAt(1, 4 + m, 0);
        b->Owner = m == 3 ? 0 : 1;  // the third isn't the player's
        b->Droids = 1;
        b->SurfaceType = 1;
        b->Stores[0] = b->Stores[1] = 3000 * m;
    }
    compute();
    CHECK(find(REQUEST_ROUTE, 1) < 0 && find(REQUEST_NOTE, 0) >= 0);  // no trade group
    ds.Game_GroupCount = 1;
    TGroup *g = Groups_At(0, 1);
    SDL_memset(g, 0, sizeof *g);
    g->Kind = 2;
    pstr_set(&g->Name, 17, "Hauler");
    g->System = 1;
    g->Planet = 5;
    g->Status = 1;
    g->Units[0][1].Count = 4;
    compute();
    int i = find(REQUEST_ROUTE, 1);
    CHECK(i >= 0 && c.requests[i].by_hand && !c.requests[i].approved && !Council_Toggle(&c, i));
    ds.Game_HomeStock[4] = 100;  // the player has brought some home
    compute();
    i = find(REQUEST_ROUTE, 1);
    CHECK(i >= 0 && c.requests[i].approved && c.requests[i].count == 2);
    CHECK(find(REQUEST_NOTE, 0) < 0);
    Council_Carry(&c);
    CHECK(Routes_Running(1) && Routes_Of(1)->StopCount == 2);
    for (int h = 0; h < 400; h++) {
        Sim_AdvanceHour();
        Sim_ProcessTravellingGroups();
        Routes_Hour();
    }
    CHECK(ds.Game_HomeStock[0] == 9000 && ds.Game_HomeStock[1] == 9000);
    compute();
    CHECK(find(REQUEST_ROUTE, 1) < 0);  // it goes round by itself
    i = find(REQUEST_REPORT, 1);
    CHECK(i >= 0 && c.requests[i].count == 3 && !Council_Toggle(&c, i));  // 18,000 t, 8,000 a load
    CHECK(SDL_strcmp(c.requests[i].text, "Hauler: 3 hauls") == 0);
    Routes_HaulsReported(1);
    CHECK(Routes_Hauls(1) == 0 && Routes_Running(1));
    // The precious first, then what New Earth has least of, and only what it has
    // room for.
    TBody *moon = PlanetInfo_BodyAt(1, 5, 1);
    for (int k = 0; k < 6; k++)
        moon->Stores[k] = 90000;
    TGroup at_moon = *g;
    at_moon.Planet = 5;
    at_moon.Moon = 1;
    SDL_memset(at_moon.Cargo, 0, sizeof at_moon.Cargo);
    ds.Game_HomeStock[5] = ds.Game_HomeStock[4] = 179000;
    ds.Game_HomeStock[3] = ds.Game_HomeStock[1] = ds.Game_HomeStock[0] = 185000;
    ds.Game_HomeStock[2] = 178500;
    Route route = {.StopCount = 1, .Stops = {{1, 5, 1}}, .State = ROUTE_DOCKED, .Next = 1};
    Council_Load(&at_moon, &route);
    CHECK(at_moon.Cargo[2] == 1500 && at_moon.Cargo[4] == 1000 && at_moon.Cargo[5] == 1000);
    CHECK(at_moon.Cargo[0] == 0 && at_moon.Cargo[1] == 0 && at_moon.Cargo[3] == 0 && moon->Stores[2] == 88500);
    SDL_memset(at_moon.Cargo, 0, sizeof at_moon.Cargo);
    for (int k = 0; k < 6; k++)
        ds.Game_HomeStock[k] = 1000 * k;
    moon->Stores[4] = 0;
    moon->Stores[5] = 3000;
    route.StopCount = 2;
    route.Stops[1] = (RouteStop){1, 6, 0};
    PlanetInfo_BodyAt(1, 6, 0)->Stores[4] = 2000;  // room is kept for it
    Council_Load(&at_moon, &route);
    CHECK(at_moon.Cargo[5] == 3000 && at_moon.Cargo[0] == 3000 && at_moon.Cargo[1] == 0);
    PlanetInfo_BodyAt(1, 6, 0)->Stores[4] = 0;
    for (int k = 0; k < 6; k++)
        moon->Stores[k] = ds.Game_HomeStock[k] = 100;
    // The player's cargo stays where it is, and full stores get nothing.
    Routes_Stop(1);
    g->Status = 1;
    g->Planet = 5;
    g->Moon = 0;
    PlanetInfo_BodyAt(1, 5, 1)->Stores[0] = 50000;
    compute();
    CHECK(find(REQUEST_ROUTE, 1) >= 0);
    g->Items[2] = 1;
    compute();
    CHECK(find(REQUEST_ROUTE, 1) < 0);
    g->Items[2] = 0;
    ds.Game_HomeStock[0] = 199000;
    compute();
    CHECK(find(REQUEST_ROUTE, 1) < 0 && find(REQUEST_NOTE, 0) < 0);
    // Without the improvement there are no routes to give.
    ds.Game_HomeStock[0] = 100;
    improvements.trade_routes = false;
    compute();
    CHECK(find(REQUEST_ROUTE, 1) < 0 && find(REQUEST_NOTE, 0) >= 0);
}

// The ore that holds the army up: more mines, else a Miner station.
static void test_expansion(void)
{
    war();
    hire(1, 2);
    Groups_At(1, 1)->Storage = 200;
    ds.Galaxy_SystemStatus[0] = 1;
    ds.Research_Products[4].State = 5;
    ds.Research_Products[4].Produced = 1;
    ds.Research_Products[6].State = 5;
    ds.Research_Products[HUNTER - 1].Stock = 1;
    ds.Research_Products[LASER - 1].Stock = 1;
    ds.Game_HomeStock[4] = 0;  // Raenium
    compute();
    int i = find(REQUEST_ORDER, 5);
    CHECK(i >= 0 && !c.requests[i].by_hand && SDL_strstr(c.requests[i].why, "Raenium") != nullptr);
    CHECK(SDL_strstr(c.requests[i].why, "Hint") != nullptr);  // no satellite has seen it
    ds.Research_Products[4].Stock = 1;
    compute();
    CHECK(find(REQUEST_ORDER, 5) < 0 && find(REQUEST_NOTE, 5) >= 0);
    ds.Game_HomeStock[4] = 100000;
    ds.Game_HomeStock[1] = 0;  // Energon, which New Earth has itself
    compute();
    i = find(REQUEST_BUILDING, 4);
    CHECK(find(REQUEST_NOTE, 5) < 0 && i >= 0 && SDL_strstr(c.requests[i].why, "Energon runs short"));
}

static void test_complaints(void)
{
    reset();
    improvements = (Improvements){0};
    hire(1, 2);
    CHECK(!Council_TakesComplaints());
    improvements.council = true;
    CHECK(Council_TakesComplaints());
    PlanetInfo_BodyAt(1, 5, 0)->Population = 200000;
    int log = ds.Message_LogCount;
    for (int day = 0; day < 3; day++)
        Sim_ProcessAllBodyEvents();
    CHECK(ds.Message_LogCount == log);
    ds.Game_StaffHired[1] = 0;  // no builder to tell: the game's own messages
    CHECK(!Council_TakesComplaints());
}

static void test_hours_left(void)
{
    reset();
    improvements = (Improvements){0};
    Council_Reset();
    ds.Game_Year = 2928;
    ds.Game_Month = 7;
    ds.Game_Day = 3;
    ds.Game_Hour = 5;
    hire(1, 2);
    CHECK(Council_HoursLeft() == -1);
    improvements.council = true;
    const int left = Council_HoursLeft();
    CHECK(left > 0 && left <= 7 * 24 && (left + 5) % 24 == 0);
    ds.Game_Hour = 6;
    CHECK(Council_HoursLeft() == left - 1);
    for (int i = 0; i < 4; i++)
        ds.Game_StaffHired[i] = 0;
    CHECK(Council_HoursLeft() == -1);  // nobody to hold it
}

int main(int argc, char *argv[])
{
    if (argc < 2 || !fs_init(argv[1])) {
        printf("no game data, skipping\n");
        return 77;
    }
    test_developer();
    test_hours_left();
    test_commander();
    test_builder();
    test_power();
    test_pilot();
    test_expansion();
    test_complaints();
    if (ok)
        printf("ok\n");
    return !ok;
}
