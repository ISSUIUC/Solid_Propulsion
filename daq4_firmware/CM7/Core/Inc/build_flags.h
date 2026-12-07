/**
 * build_flags.h - compile-time switches for temporary test code (issue #62).
 *
 * Bring-up tests are code we only want while bringing up hardware. Wrap that
 * code in these flags so it stays out of the flight build without being
 * deleted.
 *
 *   make            normal build, BRINGUP = 0, output in build/
 *   make bringup    BRINGUP = 1, all bring-up tests on, output in build_bringup/
 *
 * Turn a single test group off from the command line, e.g.
 *   make bringup THERMO_ADC_BU_TESTS=0
 *
 * Always test these with `#if FLAG`, never `#ifdef FLAG`: every flag below is
 * always defined (to 0 or 1), so `#ifdef` would always be true.
 */
#ifndef BUILD_FLAGS_H
#define BUILD_FLAGS_H

/* Master switch for all bring-up test code. Set by the Makefile. */
#ifndef BRINGUP
#define BRINGUP 0
#endif

/* Per-peripheral bring-up tests. Each one defaults to the master switch. */
#ifndef LCPT_ADC_BU_TESTS   /* ADS1235: load cell / pressure transducer ADC */
#define LCPT_ADC_BU_TESTS BRINGUP
#endif

#ifndef THERMO_ADC_BU_TESTS /* ADS7066: thermocouple ADC */
#define THERMO_ADC_BU_TESTS BRINGUP
#endif

/* A test group on without the master switch is almost always a mistake. */
#if !BRINGUP && (LCPT_ADC_BU_TESTS || THERMO_ADC_BU_TESTS)
#error "A *_BU_TESTS flag is set but BRINGUP is 0. Use `make bringup`."
#endif

#endif /* BUILD_FLAGS_H */
