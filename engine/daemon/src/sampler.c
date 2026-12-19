/*
sampler.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <math.h>
#include <stdlib.h>

static double ewma(double prev, double cur, double alpha) {
  return isnan(prev) ? cur : prev * (1 - alpha) + cur * alpha;
}

void samplerInit(Ctx *c) {
  AdaptiveSampler *s = &c->sampler;
  s->lastSample = 0;
  s->sampleMs = c->plan.sampleMs;
  s->minSampleMs = 200;
  s->maxSampleMs = 5000;
  s->cpuLoad = NAN;
  s->memPressure = NAN;
  s->adaptive = c->plan.adaptive || c->dev.sdk >= 29;
}

static int clampSample(int ms, int minMs, int maxMs) {
  if (ms < minMs) return minMs;
  if (ms > maxMs) return maxMs;
  return ms;
}

int samplerTick(Ctx *c, int64_t now) {
  (void)now;
  AdaptiveSampler *s = &c->sampler;
  Session *ses = &c->ses;

  if (!s->adaptive) return s->sampleMs;

  double memPsi = 0;
  if (c->hasPsi) {
    PsiSet ps;
    if (psiRead(&ps) > 0) {
      memPsi = ps.mem.ok ? (double)ps.mem.someUs / 1e6 : 0;
    }
  }

  double cpuUtil = 0;
  int nUtil = 0;
  for (int i = 0; i < c->topo.nCpu; i++) {
    if (!isnan(c->stUtil[i])) {
      cpuUtil += c->stUtil[i];
      nUtil++;
    }
  }
  cpuUtil = nUtil ? cpuUtil / nUtil : 0;

  s->cpuLoad = ewma(s->cpuLoad, cpuUtil / 100.0, 0.3);
  s->memPressure = ewma(s->memPressure, memPsi, 0.3);

  int targetMs = s->sampleMs;

  if (ses->active && ses->ph != phSteady) {
    targetMs = 500;
  } else if (ses->active && ses->ph == phSteady) {
    if (s->cpuLoad > 0.8 || s->memPressure > 0.5) {
      targetMs = clampSample(s->sampleMs * 2, s->minSampleMs, s->maxSampleMs);
    } else if (s->cpuLoad < 0.3 && s->memPressure < 0.1) {
      targetMs = clampSample(s->sampleMs * 3, s->minSampleMs, s->maxSampleMs);
    } else {
      targetMs = s->sampleMs;
    }
  } else {
    if (s->cpuLoad < 0.1 && s->memPressure < 0.05) {
      targetMs = clampSample(c->plan.idleMs, s->minSampleMs, s->maxSampleMs);
    } else {
      targetMs = clampSample(c->plan.sampleMs * 2, s->minSampleMs, s->maxSampleMs);
    }
  }

  int delta = targetMs - s->sampleMs;
  if (abs(delta) > s->sampleMs / 4) {
    s->sampleMs = clampSample(targetMs, s->minSampleMs, s->maxSampleMs);
  }

  return s->sampleMs;
}