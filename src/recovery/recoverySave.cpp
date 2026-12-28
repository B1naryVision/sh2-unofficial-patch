#include "recoverySave.h"

#include "../patches/matchRules.h"
#include "../replay/keyframeSerial.h"
#include "../replay/replayCommon.h"
#include "../replay/replaySession.h"
#include "recoveryFile.h"
#include "recoverySettings.h"
#include "recoveryStart.h"

#include <algorithm>
#include <cwchar>
#include <shlobj.h>
#include <windows.h>

static const DWORD SAVE_BYTES_MAX = 64 * 1024 * 1024;

bool recoveryMapsFolder(wchar_t *out, int cap) {
    wchar_t documents[MAX_PATH];

    if (SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, 0, documents) != S_OK) {
        return false;
    }

    const int length = _snwprintf(out, (size_t)cap, L"%ls\\Stronghold 2\\Maps", documents);

    if (length < 0 || length >= cap) {
        return false;
    }

    const DWORD attributes = GetFileAttributesW(out);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static bool readFile(const wchar_t *path, std::vector<uint8_t> *out) {
    const HANDLE file =
        CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    const DWORD size = GetFileSize(file, NULL);
    bool ok = size != INVALID_FILE_SIZE && size != 0 && size <= SAVE_BYTES_MAX;

    if (ok) {
        DWORD got = 0;
        out->resize(size);
        ok = ReadFile(file, out->data(), size, &got, NULL) && got == size;
    }

    CloseHandle(file);
    return ok;
}

static bool writeFile(const wchar_t *path, const std::vector<uint8_t> &data) {
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD put = 0;
    bool ok = WriteFile(file, data.data(), (DWORD)data.size(), &put, NULL) && put == data.size();
    ok = CloseHandle(file) && ok;
    return ok;
}

// The game's own save, which on its own would change the running replay.
static bool saveGame(const wchar_t *path) {
    if (!keyframeSaveBegin(false)) {
        return false;
    }

    const bool saved = replayCheckpointSave(path, 2);
    return keyframeSaveEnd(nullptr) && saved;
}

RecoverySaveResult recoverySaveMap(const wchar_t *mapPath, uint32_t differsAt) {
    if (replayNetQueuedCommands() != 0 || replayPendingPlacements() != 0) {
        return RECOVERY_SAVE_BUSY;
    }

    wchar_t temp[MAX_PATH];

    // Beside the map but with neither game extension, so no list ever shows it.
    if (_snwprintf(temp, MAX_PATH, L"%ls.tmp", mapPath) < 0) {
        return RECOVERY_SAVE_FAILED;
    }

    temp[MAX_PATH - 1] = 0;
    RecoveryInfo info;
    MatchRulesReplayPosition rules;
    matchRulesReplaySave(&rules);
    info.rules = rules.state.active;
    info.rankCap = rules.state.rankCap;
    info.koth = rules.state.koth;
    info.maker = replaySessionRecorderId();
    info.differsAt = differsAt;
    recoveryCapturePlayers(&info);
    recoverySettingsCapture(&info);

    std::vector<uint8_t> save, map;
    const bool ok = saveGame(temp) && readFile(temp, &save) &&
                    recoveryAddHeader(save, info, &map) && writeFile(temp, map) &&
                    MoveFileExW(temp, mapPath, MOVEFILE_REPLACE_EXISTING);

    if (!ok) {
        DeleteFileW(temp);
        return RECOVERY_SAVE_FAILED;
    }

    return RECOVERY_SAVE_OK;
}

bool recoveryCopyMap(const wchar_t *mapPath, const wchar_t *copyPath) {
    std::vector<uint8_t> map, copy;
    RecoveryInfo info;

    if (!readFile(mapPath, &map) || !recoveryReadHeader(map.data(), map.size(), &info)) {
        return false;
    }

    recoveryCapturePlayers(&info);
    return recoveryAddHeader(map, info, &copy) && writeFile(copyPath, copy);
}

// The files matching "<Maps>\\<pattern>", without their folder.
static std::vector<WIN32_FIND_DATAW> findMaps(const std::wstring &folder, const wchar_t *pattern) {
    std::vector<WIN32_FIND_DATAW> files;
    WIN32_FIND_DATAW file;
    const HANDLE find = FindFirstFileW((folder + pattern).c_str(), &file);

    if (find == INVALID_HANDLE_VALUE) {
        return files;
    }

    do {
        if (!(file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            files.push_back(file);
        }
    } while (FindNextFileW(find, &file));

    FindClose(find);
    return files;
}

std::wstring recoveryNewMapPath(const std::wstring &base) {
    wchar_t maps[MAX_PATH];

    if (!recoveryMapsFolder(maps, MAX_PATH)) {
        return std::wstring();
    }

    const std::wstring folder = std::wstring(maps) + L"\\";
    uint32_t last = 0;

    for (const WIN32_FIND_DATAW &file : findMaps(folder, L"*.s2m")) {
        last = std::max(last, recoveryNameNumber(file.cFileName, base));
    }

    const std::wstring number = last ? L"_" + std::to_wstring(last + 1) : std::wstring();
    const std::wstring path = folder + base + number + L".s2m";
    // recoverySaveMap writes to this name with ".tmp" added.
    return path.size() + 4 < MAX_PATH ? path : std::wstring();
}

void recoveryPruneMaps(int keep, const std::wstring &newest) {
    const std::wstring folder = newest.substr(0, newest.rfind(L'\\') + 1);
    std::vector<WIN32_FIND_DATAW> mine;

    for (const WIN32_FIND_DATAW &file : findMaps(folder, L"Recovery_*.s2m")) {
        const std::wstring path = folder + file.cFileName;
        RecoveryInfo info;

        if (_wcsicmp(path.c_str(), newest.c_str()) != 0 && recoveryReadMap(path.c_str(), &info) &&
            info.maker == replaySessionRecorderId()) {
            mine.push_back(file);
        }
    }

    std::sort(mine.begin(), mine.end(), [](const WIN32_FIND_DATAW &a, const WIN32_FIND_DATAW &b) {
        return CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) > 0;
    });

    for (size_t i = (size_t)std::max(keep - 1, 0); i < mine.size(); ++i) {
        DeleteFileW((folder + mine[i].cFileName).c_str());
    }
}

bool recoverySetAside(const std::wstring &path) {
    RecoveryInfo info;

    if (!recoveryReadMap(path.c_str(), &info)) {
        return false;
    }

    if (info.maker != replaySessionRecorderId()) {
        return DeleteFileW(path.c_str()) != 0;
    }

    // "A vs B_2" moves on to the next number of "A vs B".
    const size_t name = path.rfind(L'\\') + 1;
    std::wstring base = path.substr(name, path.rfind(L'.') - name);
    const size_t digits = base.find_last_not_of(L"0123456789") + 1;

    if (digits > 1 && digits < base.size() && base[digits - 1] == L'_') {
        base.resize(digits - 1);
    }

    const std::wstring moved = recoveryNewMapPath(base);
    return !moved.empty() && MoveFileW(path.c_str(), moved.c_str());
}
