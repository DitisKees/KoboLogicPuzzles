"""Synchronise the pinned simulator A4 profile with the pinned FreeInk SDK.

The simulator's positional initializer predates two BoardProfile members;
it accidentally sets tabBarOffsetY to 80 instead of 8. This pre-build hook
runs after dependency installation and uses named fields to prevent drift.
"""
from pathlib import Path

OLD = """inline constexpr BoardProfile EEGO_A4 = {Board::EegoA4,
                                         "eego_a4",
                                         InputStyle::DigitalButtons,
                                         DisplayController::UC8279C,
                                         0,
                                         {5, 7},
                                         {24, 24, 8, 24},
                                         768,
                                         552,
                                         {TouchController::Gslx680},
                                         6,
                                         24,
                                         18,
                                         80,
                                         80,
                                         60};"""
NEW = """inline constexpr BoardProfile EEGO_A4 = {
    .board = Board::EegoA4,
    .name = "eego_a4",
    .inputStyle = InputStyle::DigitalButtons,
    .displayController = DisplayController::UC8279C,
    .displayControllerVariant = 0,
    .input = {5, 7},
    .viewableInsets = {24, 8, 16, 8},
    .displayWidth = 768,
    .displayHeight = 552,
    .touch = {TouchController::Gslx680},
    .headerOffsetY = 6,
    .cornerRadius = 24,
    .bottomCornerRadius = 40,
    .statusBarOffsetY = 6,
    .tabBarOffsetY = 8,
    .tabBarHeightPct = 80,
    .tabBarWidthPct = 80,
    .wifiMaxTxPower = 60,
    .uiScale = 1.2f};"""


def patch_board(path):
    source = path.read_text(encoding="utf-8")
    if source.count(NEW) == 1 and OLD not in source:
        return
    if source.count(OLD) != 1 or NEW in source:
        raise ValueError(f"Unexpected A4 simulator BoardProfile: {path}")
    path.write_text(source.replace(OLD, NEW, 1), encoding="utf-8")


# Under SCons, Import loads the PlatformIO environment. Keeping patch_board
# callable separately allows a host regression test against the pinned header.
if "Import" in globals():
    Import("env")  # noqa: F821
    patch_board(Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")  # noqa: F821
                / "simulator/src/BoardConfig.h")
