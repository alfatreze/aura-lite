"""Compile DS drawing and input routines verbatim, omitting hardware-only setup."""
from pathlib import Path
import sys

source = Path(__file__).resolve().parents[2] / "arm9/source"


def part(path, first, until=None):
    text = (source / path).read_text()
    start = text.index(first)
    end = text.index(until, start) if until else len(text)
    line = 1 + text.count("\n", 0, start)
    return f'\n#line {line} "{path}"\n' + text[start:end] + "\n"


# Use the production layouts, state and handlers. A renamed boundary should fail
# the build here, rather than silently testing a stale copy of a renderer.
activity = "viewer/ActivityLogProcess.cpp"
header = "viewer/ActivityLogProcess.h"
palette = "themes/sakura/SakuraColorPalette.h"
sheet = "romBrowser/views/DisplaySettingsBottomSheetView.cpp"
view = "romBrowser/views/DisplaySettingsBottomSheetView.h"

code = (
    # Host pointers are wider than the 32-bit file offsets.
    part("gui/font/nitroFont2.cpp", "int nft2_findGlyphIdxForCharacter").replace(
        "(u32)charMapEntry", "(uintptr_t)charMapEntry")
    + part(palette, "class SakuraColorPalette", "    static void Resolve(")
    + part(palette, "    static bool IsLightThemeFolderName")
    + part(activity, "namespace\n{", "ActivityLogProcess::ActivityLogProcess(")
    + "struct ActivityLogProcess {\n"
    + part(header, "    static constexpr int BAR_H", "    IAppSettingsService& _appSettingsService")
    + "TestSettings _appSettingsService;\n"
    + part(header, "    std::unique_ptr<u16[]> _topBackBuf")
    + part(activity, "void ActivityLogProcess::BuildPalette()", "void ActivityLogProcess::LoadStats()")
    + part(activity, "void ActivityLogProcess::SwitchTab(", "void ActivityLogProcess::Run()")
    + """struct TestLog : ActivityLogProcess {
        void Exit() { _exit = true; }
        bool frame(const InputProvider& _inputRepeater) {
            bool redraw = false;
            int count = static_cast<int>(ActiveItems().size());
            do {
    """
    + part(activity, "        if (_inputRepeater.Triggered(InputKey::B) ||", "        if (redraw)")
    + "} while (false); return redraw; } };\n"
    + part(sheet, "namespace\n{", "DisplaySettingsBottomSheetView::DisplaySettingsBottomSheetView(")
    + "struct DisplaySettingsBottomSheetView : BottomSheetView {\n"
    + part(view, "    static constexpr int CHIP_COUNT", "    DisplaySettingsViewModel* _viewModel")
    + part(view, "    int _focusedChip", "    ProfilePortrait _portrait")
    + part(view, "    bool ShowPortrait()", "    void DrawPortrait(")
    + part(view, "    Rectangle GetThemesButtonRect()", "    u32 LoadIcon(")
    + part(view, "    bool HandleInput(", "    SharedPtr<View> MoveFocus(").replace(" override", "")
    + "};\n"
    + part(sheet, "Rectangle DisplaySettingsBottomSheetView::GetThemesButtonRect()",
           "void DisplaySettingsBottomSheetView::RefreshChipTexts(")
    + """void DisplaySettingsBottomSheetView::RefreshChipTexts(bool) {
        char buf[48];
        const char* profName = _viewModel->name;
    """
    + part(sheet, "    _titleLabel->SetText(_pinEntryActive", "void DisplaySettingsBottomSheetView::Update()")
    + part(sheet, "bool DisplaySettingsBottomSheetView::HandleInput(",
           "SharedPtr<View> DisplaySettingsBottomSheetView::MoveFocus(")
)
Path(sys.argv[1]).write_text(code)
