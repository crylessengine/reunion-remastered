// Port improvement (improvements.council): once a week, back in the command
// centre, the hired staff put what is pending on one page and ask leave: the
// developer the next research, the pilot routes for idle trade groups and ships, the builder what the colonies
// lack (the daily "Your people are starving" messages go there too, each with
// its remedy), the commander ships and weapons. What is approved is ordered,
// built or started then and there, by the game's own rules and prices.
//
// Buildings, ships and weapons share the credits and New Earth's ores, so they
// wait for a decision; research and routes cost nothing and are approved unless
// unticked.
// The staff only take over what the player has done once by hand: ordered such
// a piece, put up such a building, begun a research, brought ore home. It is read off the game's
// state, so nothing is stored and DOS saves work. What the army and New Earth
// need is what the open objectives (game/objectives.h) say.
#pragma once

#include <stdint.h>

#include "game/routes.h"

typedef enum : int { DEVELOPER, PILOT, BUILDER, COMMANDER, ADVISORS } Advisor;
typedef enum : int {
    REQUEST_RESEARCH,  // product `what`
    REQUEST_ORDER,     // `count` pieces of product `what`
    REQUEST_BUILDING,  // `count` buildings of kind `what` on a colony
    REQUEST_ROUTE,     // trade group `what` hauls ore home from `stops`
    REQUEST_REPORT,    // trade group `what` brought `count` loads home
    REQUEST_NOTE,      // only to be told
} RequestAction;

typedef struct CouncilRequest {
    Advisor advisor;
    RequestAction action;
    int what, count;
    int16_t system, planet, moon;
    char text[40], why[128];
    RouteStop stops[ROUTE_MAX_STOPS];
    int32_t credits, ores[6];  // for all of it
    bool by_hand;              // the player's to do: the first of its kind
    bool approved;
} CouncilRequest;

enum : int { COUNCIL_MAX = 11 };

typedef struct Council {
    int count;
    CouncilRequest requests[COUNCIL_MAX];
} Council;

// What the staff ask for in the game in DS; changes nothing in it.
void Council_Compute(Council *c);
// What the approved requests leave of the credits and of ore 1 to 6 (index 0
// is the credits).
int32_t Council_Left(const Council *c, int resource);
// Approves request i or takes that back; false if it can't be paid for beside
// the others, or isn't the staff's to do.
bool Council_Toggle(Council *c, int i);
// Does what is approved.
void Council_Carry(const Council *c);

// Loads a trade group docked at a stop of its route: precious ores first, those
// the wanted ships and weapons take before the others, and of each only what
// New Earth has room for. Room is kept for the precious ores of later stops.
void Council_Load(TGroup *g, const Route *route);

// The builder reports what a colony lacks (game/sim.c keeps quiet).
bool Council_TakesComplaints(void);
// Another game: the next council is a week away.
void Council_Reset(void);
// Holds the council when it is due (the main loop, while nothing else is on).
void Council_Frame(void);
// Hours to the next one, 0 when it only waits for the command centre; -1:
// there is none to come (switched off, or nobody hired).
int Council_HoursLeft(void);
