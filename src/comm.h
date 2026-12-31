#ifndef COMM_H
#define COMM_H

#include "const.h"
#include "inttype.h"
#include "sassert.h"

/* In-memory only (never serialized; the three former DOS EXEs are one process
 * now) and accessed solely by named field, so no packing / size contract. */
struct GameComm {
    int16 gfxInitResult;  /* f15.spr sprite-sheet buffer handle (radar/HUD sprites) */
    int16 landingType;    /* LANDING_* */
    int16 missionOutcome; /* OUTCOME_* */
    int16 trainingFlag;   /* nonzero for a training mission */
    int16 setupDetail;    /* 3 == max */
    int16 gunHits;        /* egame writes mission gun-hit count here for the debrief */
    uint16 weaponType[4]; /* weapon type indices into playerWeapons[] (0=Sidewinder,1=AMRAAM,etc) */
    int16 weaponCount[4]; /* weapon quantities per slot. After the flight see WEAPONCOUNT_* */
    int16 setupUseJoy;
    uint16 mapX; /* where the player ended up, for the debrief */
    uint16 mapY;
    int16 needSplash;   /* show splash/intro on the first START pass */
    int16 missionFlown; /* EGAME flew a mission whose result START has not recorded yet */
};

/* What egame leaves in weaponCount after the flight */
#define WEAPONCOUNT_THREAT_RATING 0 /* how dangerous the enemy was, for the score */
#define WEAPONCOUNT_LOADS 1         /* 1 plus the number of resupplies. end counts the events instead */

/* Values of landingType. egame starts with LANDING_CRASHED and changes it when the player ejects or lands. */
#define LANDING_CRASHED 1
#define LANDING_EJECTED 2
#define LANDING_SAFE 3

/* Values of missionOutcome, from finalizeMission(). end only checks for OUTCOME_SURVIVED and OUTCOME_EJECTION_FATAL. */
#define OUTCOME_SURVIVED 0       /* landed at a base, or came down by parachute */
#define OUTCOME_CRASHED 1        /* flew into the ground, or quit */
#define OUTCOME_COLLISION 2      /* flew into an object */
#define OUTCOME_CRASH_LANDING 5  /* touched down too hard, banked or with the gear up */
#define OUTCOME_EJECTION_FATAL 6 /* ejected with too much speed, roll and pitch */

/* The shared communication record. */
extern struct GameComm *commonInfo;

struct Game {
    uint16 pilotIdx;
    char pilotName[22];
    uint16 rank;
    uint16 medals;
    uint16 bestScore;    /* of a single mission */
    uint16 timesEjected; /* and survived. The third time ends the career */
    int32 totalScore;
    uint16 theater;
    int16 isCampaignMission;
    uint16 missionReady;
    int16 difficulty;
    /* egame always sets this to 1, so its code for 0 and 2 never runs.
     * 0: no turbulence, and most crashes into the ground or on landing are not fatal.
     * 2: stalls drop the nose faster, brakes are weaker, no automatic pull-up near the ground. */
    uint16 flightRealism;
    int16 rand;
    int16 missionScore; /* of the last mission, 0 for training. If not 0 the pilot can move up in the hall of fame */
    int16 careerState;  /* CAREER_* */
};

/* Values of careerState */
#define CAREER_ACTIVE 0
#define CAREER_DESK_JOB 1 /* ejected too often */
#define CAREER_DEAD 2

/* Exit codes of start and end when the game goes on. f15 stops at any other. */
#define EXIT_MENU 12
#define EXIT_DEBRIEF 0x23

/* The shared Game record. */
extern struct Game *gameVars;

#endif /* COMM_H */
