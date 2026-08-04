#pragma once

#include <cstdint>

struct CarcolsEditResult {
    bool ok;
    char message[256];
};

// Updates <flashiness><delta value="..."/> for siren N (1-based). Rotation block untouched.
CarcolsEditResult CarcolsUpdateFlashinessDelta(const char* filePath, int sirenIndex1Based,
                                               float deltaRadians);

// Updates <color value="0xAARRGGBB"/> for siren N (1-based).
CarcolsEditResult CarcolsUpdateSirenColor(const char* filePath, int sirenIndex1Based,
                                          uint32_t colorArgb);
