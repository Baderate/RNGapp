#pragma once
#include <algorithm>

// Logical-pixel vertical geometry, independent of Windows handles for verification.
struct GuiVerticalLayout
{
    int titleTop, subtitleTop, fileLabelTop, buttonsTop, filesTop, fileHeight;
    int outputLabelTop, outputTop, actionsTop, actionHeight, statusTop, progressTop;
    int bottomLabelTop, bottomTop, bottomHeight;
};

inline GuiVerticalLayout MakeGuiVerticalLayout(int height)
{
    GuiVerticalLayout v{};
    v.titleTop = 20; v.subtitleTop = 57;
    v.fileLabelTop = 104; v.buttonsTop = 97;
    v.filesTop = 145;
    v.fileHeight = std::clamp((height - 430) / 3, 68, 170);
    v.outputLabelTop = v.filesTop + v.fileHeight + 32;
    v.outputTop = v.outputLabelTop + 30;
    v.actionsTop = v.outputTop + 54; v.actionHeight = 38;
    v.statusTop = v.actionsTop + 48;
    v.progressTop = v.statusTop + 29;
    v.bottomLabelTop = v.progressTop + 32;
    v.bottomTop = v.bottomLabelTop + 32;
    v.bottomHeight = std::max(40, height - v.bottomTop - 28);
    return v;
}
