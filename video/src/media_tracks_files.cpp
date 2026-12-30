#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <filesystem>
#include <string>
#include <vector>

namespace video {

std::vector<std::string> selectTrackFiles() {
	std::vector<wchar_t> buffer(65536);
	OPENFILENAMEW dialog{};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = GetActiveWindow();
	dialog.lpstrFilter = L"WAV files\0*.wav;*.wave\0\0";
	dialog.lpstrFile = buffer.data();
	dialog.nMaxFile = DWORD(buffer.size());
	dialog.lpstrTitle = L"Load WAV tracks";
	dialog.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameW(&dialog)) return {};
	const std::filesystem::path first(buffer.data());
	const wchar_t* name = buffer.data() + first.native().size() + 1;
	if (!*name) return {first.u8string()};
	std::vector<std::string> paths;
	for (; *name; name += std::wcslen(name) + 1)
		paths.push_back((first / name).u8string());
	return paths;
}

} // namespace video
#endif
