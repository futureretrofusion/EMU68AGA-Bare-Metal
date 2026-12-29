/* What the Pi 4's start-up screen calls the kernel; from machine/VERSION. */
#ifndef FRF_PI4_POST_VERSIONS_H
#define FRF_PI4_POST_VERSIONS_H
#include "frf_pi3_build_version.h"
#include "frf_versions.h"
#define FRF_POST_PI4_VERSION FRF_PI3_RELEASE_VERSION
#define FRF_POST_AGA_VERSION "AGA-STORM " FRF_AGASTORM_VERSION
#define FRF_POST_DATE __DATE__
#define FRF_POST_FRF_LABEL "FRF " FRF_PI3_RELEASE_VERSION
#define FRF_POST_AGA_LABEL FRF_POST_AGA_VERSION
#define FRF_POST_USB_LABEL "PI4 ARM USB"
#endif
