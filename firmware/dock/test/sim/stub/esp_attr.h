#pragma once
// RTC slow memory that keeps its contents through a software restart: the
// simulation copies this section across simulated restarts (harness.cpp).
#define RTC_NOINIT_ATTR __attribute__((section("sim_rtc_noinit")))
#define RTC_DATA_ATTR
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
