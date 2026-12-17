#pragma once

#if defined(__FreeBSD__)
#include <dev/evdev/input-event-codes.h>
#else
#include <linux/input-event-codes.h>
#endif
