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

int main(int argc, char *argv[])
{
    if (argc < 2 || !fs_init(argv[1])) {
        printf("no game data, skipping\n");
        return 77;
    }
    test_developer();
    test_commander();
    test_builder();
    test_power();
    test_complaints();
    if (ok)
        printf("ok\n");
    return !ok;
}
