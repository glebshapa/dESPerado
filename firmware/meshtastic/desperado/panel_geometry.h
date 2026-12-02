// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "screen_calibration.h"
#include <Preferences.h>

// Read once per boot. Only dESPerado OS writes panel geometry.
struct PanelGeometry {
    ScreenCorners corners;
    int rotation = 1;
    PanelGeometry() {
        Preferences settings;
        if (!settings.begin("desperado", true)) return;
        rotation = settings.getUChar("rot_v2", 1) == 3 ? 3 : 1;
        ScreenCorners saved;
        if (settings.getBytesLength("screen_quad") == sizeof(saved.points) &&
            settings.getBytes("screen_quad", saved.points, sizeof(saved.points)) == sizeof(saved.points) &&
            saved.isValid())
            corners = rotation == 3 ? saved.flipped() : saved;
        settings.end();
    }
};

inline const PanelGeometry& panelGeometry() {
    static const PanelGeometry panel;
    return panel;
}
