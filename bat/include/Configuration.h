#ifndef CONFIGURATION_H
#define CONFIGURATION_H

// Debug level: 0=silent, 1=key events, 2=verbose (compile-time only)
#define DEBUG 0

// Set to 1 to clear all NVRAM on next boot (FCC history + battery state lost).
// Set back to 0 and recompile afterwards. Settings are kept.
#define INITIALIZE_NVRAM 0

#define FUELGAUGEBAT_VERSION  2201

#endif // CONFIGURATION_H
