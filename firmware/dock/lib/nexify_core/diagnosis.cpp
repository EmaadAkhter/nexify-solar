#include "diagnosis.h"

void Diagnosis::reset() {
  lowSince_ = 0; haveLast_ = false; stepCount_ = 0; highPrCount_ = 0;
  wiringLatched_ = false; normalSince_ = 0; last_ = DiagResult();
}

static bool within(float a, float b, float tol) {
  if (!(b > 0)) return false;
  float r = a / b;
  return r >= 1.0f - tol && r <= 1.0f + tol;
}

DiagResult Diagnosis::update(const DiagInputs &in) {
  DiagResult r;
  const bool skyKnown = !isnan(in.gSky);
  r.layersOk = 0x01 | 0x02;                 // reference cells are always read
  if (!isnan(in.dustIndex)) r.layersOk |= 0x04;
  if (skyKnown) r.layersOk |= 0x08;

  // ---- Too dark to judge (night, dawn, dusk, heavy cloud) -------------------
  if (in.sunElevation < 5.0f || in.gClean < c_.gJudgeMin) {
    lowSince_ = 0; stepCount_ = 0; haveLast_ = false;
    bool clearSkyStrong = in.gClearSky > 400 && in.sunElevation > 15.0f;
    bool cellLow = in.gClean < c_.cloudFraction * in.gClearSky;
    bool skyLowToo = !skyKnown || in.gSky < c_.cloudFraction * in.gClearSky;
    // A covered clean cell reads less than its twin beside it; a cloud dims both.
    // (The hourly sky data can't see a passing cloud, so it can't tell them apart.)
    bool twinSeesMore = in.gTwin > 1.15f * in.gClean + 20.0f;
    if (clearSkyStrong && cellLow && (skyLowToo || !twinSeesMore)) {
      r.verdict = NX_V_CLOUD; r.confidence = skyKnown ? (skyLowToo ? 85 : 50) : 60;
      r.reason = skyLowToo ? "Sunlight is low and the sky data agrees: cloud. No action."
                           : "Both reference cells see less sun than the sky data: a passing cloud. No action.";
    } else if (clearSkyStrong && cellLow && !skyLowToo) {
      // Clean cell says dark, sky data and the twin cell say bright: the clean cell is dirty or covered.
      r.verdict = NX_V_REF_FAULT; r.confidence = 55;
      r.reason = "The clean reference reads far below the sky data and its twin. Check that cell.";
    } else {
      r.verdict = NX_V_LOW_LIGHT; r.confidence = 100;
      r.reason = "Too little sunlight to judge the panel.";
    }
    last_ = r;
    return r;
  }

  r.pr = in.pExp > 0.1f ? in.pMeas / in.pExp : NAN;
  if (isnan(r.pr)) { r.verdict = NX_V_STARTING; last_ = r; return r; }
  r.lossPct = r.pr < 1.0f ? (1.0f - r.pr) * 100.0f : 0.0f;

  // ---- Impossible reading: panel beats what the clean cell allows ----------
  if (r.pr > c_.prImpossible) {
    if (++highPrCount_ >= 3) {
      r.verdict = NX_V_REF_FAULT; r.confidence = 80;
      r.reason = "The panel makes more than the clean reference allows: the reference is dirty or stuck.";
      haveLast_ = true; lastPr_ = r.pr; lastG_ = in.gClean;
      last_ = r;
      return r;
    }
  } else {
    highPrCount_ = 0;
  }

  // ---- Sudden step or open circuit: skip the persistence filter -----------
  bool openCircuit = in.panelV < 0.5f && in.panelI < 0.02f;
  bool step = false;
  if (haveLast_) {
    float gChange = fabsf(in.gClean - lastG_) / (lastG_ > 1 ? lastG_ : 1);
    step = (lastPr_ - r.pr) >= c_.stepDrop && gChange < c_.stepMaxGChange;
  }
  if (step || (stepCount_ > 0 && r.pr < c_.prLow - c_.stepDrop * 0.5f)) stepCount_++;
  else stepCount_ = 0;
  haveLast_ = true; lastPr_ = r.pr; lastG_ = in.gClean;

  if (openCircuit || stepCount_ >= 2) {   // seen on two readings in a row (≈20 s)
    wiringLatched_ = true; normalSince_ = 0;
  }
  if (wiringLatched_) {
    if (r.pr >= c_.prLow) {
      if (normalSince_ == 0) normalSince_ = in.t;
      if (in.t - normalSince_ >= c_.wiringClearS) wiringLatched_ = false;
    } else {
      normalSince_ = 0;
    }
    if (wiringLatched_) {
      r.verdict = NX_V_WIRING; r.confidence = openCircuit ? 90 : 80;
      r.reason = openCircuit ? "No voltage from the panel in full sun: open circuit or loose connector."
                             : "Output dropped in one step while sunlight stayed steady: wiring or connector fault.";
      last_ = r;
      return r;
    }
  }

  // ---- Normal output ---------------------------------------------------------
  if (r.pr >= c_.prLow) {
    lowSince_ = 0;
    r.verdict = NX_V_HEALTHY; r.confidence = 90;
    r.reason = "Output matches what the sunlight should give.";
    last_ = r;
    return r;
  }

  // ---- Low output: wait out the persistence filter ---------------------------
  if (lowSince_ == 0) lowSince_ = in.t;
  if (in.t - lowSince_ < c_.persistS) {
    r.verdict = NX_V_WATCHING; r.confidence = 50;
    r.reason = "Output is low. Waiting a while in case it is a passing cloud.";
    last_ = r;
    return r;
  }

  // ---- Two-source rule: is sunlight really normal? ---------------------------
  int sunlightNormal = 1;                    // the clean cell already reads >= gJudgeMin
  bool skySaysLow = false;
  if (skyKnown) {
    if (within(in.gSky, in.gClean, c_.skyAgree)) sunlightNormal++;
    else if (in.gSky < in.gClean * (1.0f - c_.skyAgree)) skySaysLow = true;
  } else if (in.gClearSky > 0 && in.gClean >= 0.85f * in.gClearSky) {
    sunlightNormal++;                        // offline: a clearly clear-sky day counts
  }
  if (c_.trustCleanCell && !skySaysLow && sunlightNormal < 2) sunlightNormal = 2;
  // No clock and no internet: there is no second source to ask. The clean cell is
  // trusted only for a dust call that the dust sensor, which has its own light
  // and doesn't depend on the clean cell, agrees with.
  bool alone = false;
  if (sunlightNormal < 2 && !skyKnown && !(in.gClearSky > 0) && c_.aloneNeedsBothLayers) {
    sunlightNormal = 2;
    alone = true;
  }
  if (sunlightNormal < 2) {
    if (skySaysLow) {
      r.verdict = NX_V_CLOUD; r.confidence = 55;
      r.reason = "Sky data shows less sunlight than the reference: treating it as cloud.";
    } else {
      r.verdict = NX_V_UNCERTAIN; r.confidence = 30;
      r.reason = "Only one source says sunlight is normal. Logging, no action.";
    }
    last_ = r;
    return r;
  }

  // ---- Classify the cause ----------------------------------------------------
  int dustVotes = 0;
  if (!isnan(in.soilingRatio) && in.soilingRatio < c_.soilingRatioDusty) dustVotes++;
  if (!isnan(in.dustIndex) && in.dustIndex > c_.dustIndexDusty) dustVotes++;
  bool shade = in.ivFresh && in.iv.valid && in.iv.humps >= 2;
  bool resist = in.ivFresh && in.iv.valid && in.rsBaseline > 0 &&
                in.iv.rsOhm > c_.rsRiseFault * in.rsBaseline && in.iv.rsOhm > in.rsBaseline + c_.rsRiseMinOhm;

  if (alone) {
    if (dustVotes == 2 && !shade) {
      r.verdict = NX_V_DUST; r.confidence = 75;
      r.reason = "No clock or internet to cross-check the sunlight, but the twin cell and the dust sensor both see dust.";
    } else {
      r.verdict = NX_V_UNCERTAIN; r.confidence = 30;
      r.reason = "Output is low, with no clock or internet to cross-check the sunlight. Logging, no action.";
    }
  } else if (dustVotes == 2 && !shade) {
    r.verdict = NX_V_DUST; r.confidence = 90;
    r.reason = "Sunlight is normal, the twin cell and the dust sensor both see dust.";
  } else if (dustVotes == 1 && !shade && !resist) {
    r.verdict = NX_V_DUST; r.confidence = 65;
    r.reason = "Sunlight is normal and one dust layer sees dust; the I–V curve shows no shading step.";
  } else if (shade && dustVotes == 0) {
    r.verdict = NX_V_SHADE; r.confidence = 80;
    r.reason = "The I–V curve has a step: part of the panel is shaded.";
  } else if (resist && dustVotes == 0) {
    r.verdict = NX_V_WIRING; r.confidence = 70;
    r.reason = "Series resistance has risen since the last clean sweep: check connectors.";
  } else {
    r.verdict = NX_V_UNCERTAIN; r.confidence = 35;
    r.reason = dustVotes == 0 ? "Output is low but no layer explains why. Logging, no action."
                              : "Dust and shading signs at the same time. Logging, no action.";
  }
  last_ = r;
  return r;
}
