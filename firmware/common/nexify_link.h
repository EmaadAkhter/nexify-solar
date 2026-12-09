// nexify_link.h — the radio messages between the dock (ESP32 #1) and the
// indoor control box (ESP32 #2). Shared by both firmwares; change both
// together and bump NX_LINK_VERSION when the layout changes.
#pragma once
#include <stdint.h>

#define NX_LINK_MAGIC   0x4E58u   // "NX"
#define NX_LINK_VERSION 1
// Packets carry this key so a neighbour's ESP-NOW traffic is ignored.
// Change it per installation (both boards must match).
#ifndef NX_PAIR_KEY
#define NX_PAIR_KEY 0x5EED2026u
#endif

enum NxPacketType : uint8_t {
  NX_PKT_STATUS  = 1,   // dock -> box, every 2 s
  NX_PKT_COMMAND = 2,   // box -> dock
  NX_PKT_ACK     = 3,   // dock -> box, answer to a command
};

// What the system thinks is going on. Same numbers in the cloud and the dashboard.
enum NxVerdict : uint8_t {
  NX_V_STARTING   = 0,  // not enough data yet
  NX_V_HEALTHY    = 1,  // output matches what the sunlight should give
  NX_V_LOW_LIGHT  = 2,  // night, dawn/dusk, too dark to judge
  NX_V_CLOUD      = 3,  // cloud: output low because sunlight is low → no action
  NX_V_DUST       = 4,  // dust on the panels → clean
  NX_V_SHADE      = 5,  // new shadow → check for an obstruction
  NX_V_WIRING     = 6,  // wiring / connector fault → call the installer
  NX_V_REF_FAULT  = 7,  // a reference sensor is dirty or stuck → clean the cell
  NX_V_UNCERTAIN  = 8,  // sources disagree → keep logging, no action
  NX_V_WATCHING   = 9,  // output is low, waiting out the 10-minute filter
};

enum NxAction : uint8_t {
  NX_A_NONE = 0,
  NX_A_CLEAN_SCHEDULED = 1,  // robot will clean at the next dawn/dusk window
  NX_A_CLEANING = 2,
  NX_A_CHECK_SHADE = 3,
  NX_A_CALL_INSTALLER = 4,
  NX_A_CLEAN_REF_CELL = 5,
  NX_A_VERIFYING = 6,        // after a clean: waiting for good sun to confirm recovery
};

enum NxRobotState : uint8_t {
  NX_R_DOCKED = 0,
  NX_R_HOMING = 1,
  NX_R_DRY_OUT = 2,
  NX_R_DRY_BACK = 3,
  NX_R_CHECKING = 4,
  NX_R_MIST_OUT = 5,
  NX_R_MIST_BACK = 6,
  NX_R_FAULT = 7,
  NX_R_ABORTING = 8,
};

enum NxCommand : uint8_t {
  NX_CMD_PING = 0,
  NX_CMD_CLEAN_NOW = 1,
  NX_CMD_ABORT = 2,
  NX_CMD_SWEEP_NOW = 3,
};

// Status flags
#define NX_F_WIFI      0x01
#define NX_F_CLOUD_OK  0x02
#define NX_F_TIME_OK   0x04
#define NX_F_SKY_OK    0x08
#define NX_F_SWEEPING  0x10

#pragma pack(push, 1)
struct NxHeader {
  uint16_t magic;
  uint8_t  version;
  uint8_t  type;
  uint32_t pairKey;
  uint32_t seq;
};

struct NxStatusPacket {
  NxHeader h;
  uint32_t epoch;          // unix time, 0 if unknown
  float panelV, panelI, panelP;   // measured
  float expectedP;         // what the sunlight should give
  float pr;                // performance ratio, measured / expected
  float gClean, gTwin;     // W/m² from the clean and twin reference cells
  float soilingRatio;      // twin ÷ clean, 1.0 = clean
  float dustIndex;         // % above the clean-glass baseline
  float tPanel, tAir;      // °C
  float lossPct;           // % below expected
  uint8_t verdict;         // NxVerdict
  uint8_t confidence;      // 0..100
  uint8_t action;          // NxAction
  uint8_t robotState;      // NxRobotState
  uint8_t robotProgress;   // 0..100 through the current run
  uint8_t flags;           // NX_F_*
  uint8_t layersOk;        // bitmask: 1 clean cell, 2 twin, 4 dust, 8 sky
  uint8_t reserved;
  uint32_t lastSweepEpoch;
  float lastPmax;          // W, from the last I–V sweep
  uint32_t nextCleanEpoch; // 0 = none planned
};

struct NxCommandPacket {
  NxHeader h;
  uint8_t command;         // NxCommand
};

struct NxAckPacket {
  NxHeader h;
  uint32_t ackSeq;         // seq of the command being answered
  uint8_t  accepted;       // 1 yes, 0 refused
  char     reason[40];     // short text for the screen
};
#pragma pack(pop)

static inline void nxFillHeader(NxHeader &h, NxPacketType t, uint32_t seq) {
  h.magic = NX_LINK_MAGIC; h.version = NX_LINK_VERSION; h.type = t;
  h.pairKey = NX_PAIR_KEY; h.seq = seq;
}
static inline bool nxHeaderOk(const uint8_t *d, int len, NxPacketType t, int expectLen) {
  if (len != expectLen) return false;
  const NxHeader *h = (const NxHeader *)d;
  return h->magic == NX_LINK_MAGIC && h->version == NX_LINK_VERSION &&
         h->type == t && h->pairKey == NX_PAIR_KEY;
}

static inline const char *nxVerdictName(uint8_t v) {
  switch (v) {
    case NX_V_HEALTHY: return "healthy";   case NX_V_LOW_LIGHT: return "low_light";
    case NX_V_CLOUD: return "cloud";       case NX_V_DUST: return "dust";
    case NX_V_SHADE: return "shade";       case NX_V_WIRING: return "wiring";
    case NX_V_REF_FAULT: return "ref_fault"; case NX_V_UNCERTAIN: return "uncertain";
    case NX_V_WATCHING: return "watching"; default: return "starting";
  }
}
static inline const char *nxRobotName(uint8_t r) {
  switch (r) {
    case NX_R_DOCKED: return "docked";   case NX_R_HOMING: return "homing";
    case NX_R_DRY_OUT: return "dry_out"; case NX_R_DRY_BACK: return "dry_back";
    case NX_R_CHECKING: return "checking"; case NX_R_MIST_OUT: return "mist_out";
    case NX_R_MIST_BACK: return "mist_back"; case NX_R_ABORTING: return "aborting";
    default: return "fault";
  }
}
static inline const char *nxActionName(uint8_t a) {
  switch (a) {
    case NX_A_CLEAN_SCHEDULED: return "clean_scheduled"; case NX_A_CLEANING: return "cleaning";
    case NX_A_CHECK_SHADE: return "check_shade"; case NX_A_CALL_INSTALLER: return "call_installer";
    case NX_A_CLEAN_REF_CELL: return "clean_ref_cell"; case NX_A_VERIFYING: return "verifying";
    default: return "none";
  }
}
