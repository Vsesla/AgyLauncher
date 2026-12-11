#define UNICODE
#define _UNICODE
#define NOMINMAX

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), result.data(), size);
    return result;
}

fs::path GetLastLocationFilePath() {
    wchar_t localAppData[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return fs::path(localAppData) / L"AgyLauncher" / L"last_dir.txt";
    }
    std::error_code ec;
    fs::path tempDir = fs::temp_directory_path(ec);
    if (!ec && !tempDir.empty()) {
        return tempDir / L"AgyLauncher_last_dir.txt";
    }
    return fs::path(L"last_dir.txt");
}

fs::path LoadLastLocation() {
    fs::path stateFile = GetLastLocationFilePath();
    std::ifstream in(stateFile, std::ios::binary);
    if (!in.is_open()) {
        return {};
    }

    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    while (!content.empty() && (content.back() == '\n' || content.back() == '\r')) {
        content.pop_back();
    }
    if (content.empty()) {
        return {};
    }

    fs::path savedPath(Utf8ToWide(content));
    std::error_code ec;
    if (fs::exists(savedPath, ec) && !ec && fs::is_directory(savedPath, ec) && !ec) {
        return savedPath;
    }
    return {};
}

void SaveLastLocation(const fs::path& dir) {
    if (dir.empty()) return;
    fs::path stateFile = GetLastLocationFilePath();
    std::error_code ec;
    if (stateFile.has_parent_path()) {
        fs::create_directories(stateFile.parent_path(), ec);
    }

    std::ofstream out(stateFile, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return;
    }
    std::string utf8 = WideToUtf8(dir.wstring());
    out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
}

void ClearScreen() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!GetConsoleScreenBufferInfo(hOut, &csbi)) return;

    DWORD cellCount = static_cast<DWORD>(csbi.dwSize.X) * static_cast<DWORD>(csbi.dwSize.Y);
    DWORD count = 0;
    COORD homeCoords{0, 0};

    FillConsoleOutputCharacterW(hOut, L' ', cellCount, homeCoords, &count);
    FillConsoleOutputAttribute(hOut, csbi.wAttributes, cellCount, homeCoords, &count);
    SetConsoleCursorPosition(hOut, homeCoords);
}

void SetConsoleColor(WORD attributes) {
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), attributes);
}

void ResetConsoleColor() {
    SetConsoleColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

std::wstring ReadUtf8LineFromConsole() {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    std::wstring buffer;
    wchar_t ch = 0;
    DWORD read = 0;

    // Switch temporarily to line-input mode for comfortable typing (supports Cyrillic/Backspace).
    DWORD oldMode = 0;
    GetConsoleMode(hIn, &oldMode);
    SetConsoleMode(hIn, ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);

    while (ReadConsoleW(hIn, &ch, 1, &read, nullptr) && read == 1) {
        if (ch == L'\r') {
            continue;
        }
        if (ch == L'\n') {
            break;
        }
        buffer.push_back(ch);
    }

    SetConsoleMode(hIn, oldMode);
    return buffer;
}

std::vector<fs::path> GetAvailableDrives() {
    std::vector<fs::path> drives;
    DWORD len = GetLogicalDriveStringsW(0, nullptr);
    if (len == 0) return drives;

    std::wstring buffer(len + 1, L'\0');
    if (GetLogicalDriveStringsW(len, buffer.data()) == 0) return drives;

    const wchar_t* ptr = buffer.c_str();
    while (*ptr != L'\0') {
        drives.emplace_back(ptr);
        ptr += wcslen(ptr) + 1;
    }
    return drives;
}

std::string DescribeDriveType(const fs::path& drive) {
    UINT type = GetDriveTypeW(drive.c_str());
    switch (type) {
        case DRIVE_FIXED:     return "Локальный диск";
        case DRIVE_REMOVABLE: return "Съемный диск";
        case DRIVE_REMOTE:    return "Сетевой диск";
        case DRIVE_CDROM:     return "CD/DVD";
        case DRIVE_RAMDISK:   return "RAM-диск";
        default:              return "Диск";
    }
}

std::vector<fs::path> ListSubdirectories(const fs::path& dir, std::string& errorMsg) {
    std::vector<fs::path> folders;
    errorMsg.clear();

    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        errorMsg = "Не удалось открыть каталог: " + ec.message();
        return folders;
    }

    for (const auto& entry : it) {
        std::error_code entryEc;
        if (entry.is_directory(entryEc) && !entryEc) {
            folders.push_back(entry.path());
        }
    }

    std::sort(folders.begin(), folders.end(), [](const fs::path& a, const fs::path& b) {
        return a.filename().wstring() < b.filename().wstring();
    });
    return folders;
}

enum class KeyAction {
    None,
    Up,
    Down,
    Enter,
    Back,
    OpenAgy,
    OpenLast,
    NewFolder,
    Drives,
    Quit
};

void WaitForAnyKey() {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    INPUT_RECORD rec{};
    DWORD read = 0;
    while (ReadConsoleInputW(hIn, &rec, 1, &read) && read == 1) {
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) {
            WORD vk = rec.Event.KeyEvent.wVirtualKeyCode;
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && vk != VK_CAPITAL) {
                return;
            }
        }
    }
}

KeyAction ReadMenuKey() {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    INPUT_RECORD rec{};
    DWORD read = 0;

    while (ReadConsoleInputW(hIn, &rec, 1, &read) && read == 1) {
        if (rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) {
            continue;
        }

        // Virtual-Key codes are layout-independent (O/N/D/Q work even on Russian layout).
        switch (rec.Event.KeyEvent.wVirtualKeyCode) {
            case VK_UP:     return KeyAction::Up;
            case VK_DOWN:   return KeyAction::Down;
            case VK_RETURN: return KeyAction::Enter;
            case VK_BACK:   return KeyAction::Back;
            case VK_ESCAPE: return KeyAction::Quit;
            case 'O':       return KeyAction::OpenAgy;
            case 'L':       return KeyAction::OpenLast;
            case 'N':       return KeyAction::NewFolder;
            case 'D':       return KeyAction::Drives;
            case 'Q':       return KeyAction::Quit;
            default:        return KeyAction::None;
        }
    }
    return KeyAction::None;
}

struct DriveChoice {
    fs::path path;
    bool launchImmediately = false;
    bool cancelled = false;
};

DriveChoice ChooseDrive() {
    auto drives = GetAvailableDrives();
    fs::path lastDir = LoadLastLocation();
    bool hasLastDir = !lastDir.empty();

    if (drives.empty() && !hasLastDir) {
        ClearScreen();
        std::cout << "Не найдено ни одного доступного диска.\n";
        std::cout << "Нажмите любую клавишу для выхода...\n";
        WaitForAnyKey();
        return {{}, false, true};
    }

    int fixedCount = hasLastDir ? 1 : 0;
    int totalItems = fixedCount + static_cast<int>(drives.size());
    int selected = 0;

    while (true) {
        ClearScreen();
        SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        std::cout << "=== Agy Launcher: Выбор диска ===\n\n";
        ResetConsoleColor();

        for (int i = 0; i < totalItems; ++i) {
            std::string label;
            if (hasLastDir && i == 0) {
                label = "[*] Последнее место: " + WideToUtf8(lastDir.wstring());
            } else {
                const fs::path& drive = drives[i - fixedCount];
                label = WideToUtf8(drive.wstring()) + "  (" + DescribeDriveType(drive) + ")";
            }

            if (i == selected) {
                SetConsoleColor(BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                std::cout << " > " << label << " ";
                ResetConsoleColor();
                std::cout << "\n";
            } else {
                std::cout << "   " << label << "\n";
            }
        }

        std::cout << "\nУправление:\n";
        std::cout << "  [Вверх/Вниз] - выбор   [Enter] - открыть выбранное\n";
        std::cout << "  [O] - открыть agy прямо в выбранном диске\n";
        if (hasLastDir) {
            std::cout << "  [L] - открыть agy в последнем месте\n";
        }
        std::cout << "  [Q / Esc] - выход\n";

        KeyAction action = ReadMenuKey();
        if (action == KeyAction::Up) {
            selected = (selected - 1 + totalItems) % totalItems;
        } else if (action == KeyAction::Down) {
            selected = (selected + 1) % totalItems;
        } else if (action == KeyAction::Enter) {
            if (hasLastDir && selected == 0) {
                return {lastDir, true, false};
            }
            return {drives[selected - fixedCount], false, false};
        } else if (action == KeyAction::OpenAgy) {
            if (hasLastDir && selected == 0) {
                return {lastDir, true, false};
            }
            return {drives[selected - fixedCount], true, false};
        } else if (action == KeyAction::OpenLast && hasLastDir) {
            return {lastDir, true, false};
        } else if (action == KeyAction::Quit) {
            return {{}, false, true};
        }
    }
}

fs::path CreateNewFolderPrompt(const fs::path& currentDir, std::string& statusMsg) {
    ClearScreen();
    SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
    std::cout << "=== Создание новой папки ===\n\n";
    ResetConsoleColor();
    std::cout << "Текущий путь: " << WideToUtf8(currentDir.wstring()) << "\n\n";
    std::cout << "Введите имя новой папки (пусто - отмена): ";

    std::wstring folderName = ReadUtf8LineFromConsole();
    if (folderName.empty()) {
        statusMsg = "Создание папки отменено.";
        return {};
    }

    fs::path newPath = currentDir / folderName;
    std::error_code ec;
    if (fs::exists(newPath, ec)) {
        statusMsg = "Папка уже существует: " + WideToUtf8(folderName);
        return newPath;
    }

    if (fs::create_directories(newPath, ec)) {
        statusMsg = "Папка создана: " + WideToUtf8(folderName);
        return newPath;
    }

    statusMsg = "Ошибка создания папки: " + ec.message();
    return {};
}

bool LaunchAgyInDirectory(const fs::path& targetDir) {
    ClearScreen();
    SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
    std::cout << "Запуск agy в папке:\n  " << WideToUtf8(targetDir.wstring()) << "\n\n";
    ResetConsoleColor();

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    // First try agy.exe via PATH
    std::wstring cmd = L"agy.exe";
    BOOL ok = CreateProcessW(
        nullptr,
        cmd.data(),
        nullptr,
        nullptr,
        TRUE,
        0,
        nullptr,
        targetDir.c_str(),
        &si,
        &pi
    );

    if (!ok) {
        // Fallback to %LOCALAPPDATA%\agy\bin\agy.exe
        wchar_t localAppData[MAX_PATH]{};
        DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            fs::path agyPath = fs::path(localAppData) / L"agy" / L"bin" / L"agy.exe";
            if (fs::exists(agyPath)) {
                std::wstring fallbackCmd = L"\"" + agyPath.wstring() + L"\"";
                ok = CreateProcessW(
                    agyPath.c_str(),
                    fallbackCmd.data(),
                    nullptr,
                    nullptr,
                    TRUE,
                    0,
                    nullptr,
                    targetDir.c_str(),
                    &si,
                    &pi
                );
            }
        }
    }

    if (!ok) {
        DWORD err = GetLastError();
        SetConsoleColor(FOREGROUND_RED | FOREGROUND_INTENSITY);
        std::cout << "Не удалось запустить agy.exe (код ошибки: " << err << ").\n";
        std::cout << "Убедитесь, что agy.exe установлен и добавлен в PATH.\n";
        ResetConsoleColor();
        std::cout << "Нажмите любую клавишу...\n";
        WaitForAnyKey();
        return false;
    }

    SaveLastLocation(targetDir);

    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}

fs::path BrowseFolder(fs::path currentDir, bool& goBackToDrives, bool& quitApp) {
    goBackToDrives = false;
    quitApp = false;
    std::string statusMsg;
    fs::path lastDir = LoadLastLocation();
    bool hasLastDir = !lastDir.empty();

    while (true) {
        std::string listErr;
        std::vector<fs::path> subdirs = ListSubdirectories(currentDir, listErr);
        if (!listErr.empty()) {
            statusMsg = listErr;
        }

        // Build menu items:
        // Index 0: "[Открыть agy здесь]"
        // Index 1: "[+ Создать новую папку]"
        // Index 2 (if has parent != currentDir): ".. (Наверх)"
        // Remaining: subdirectories
        bool hasParent = currentDir.has_parent_path() && currentDir.parent_path() != currentDir;
        int fixedCount = hasParent ? 3 : 2;
        int totalItems = fixedCount + static_cast<int>(subdirs.size());
        int selected = 0;

        // Simple scrolling window if there are many folders
        const int maxVisible = 18;
        int scrollOffset = 0;

        while (true) {
            if (selected < scrollOffset) {
                scrollOffset = selected;
            } else if (selected >= scrollOffset + maxVisible) {
                scrollOffset = selected - maxVisible + 1;
            }

            ClearScreen();
            SetConsoleColor(FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
            std::cout << "=== Agy Launcher: Выбор папки ===\n";
            ResetConsoleColor();
            std::cout << "Путь: " << WideToUtf8(currentDir.wstring()) << "\n";
            if (!statusMsg.empty()) {
                SetConsoleColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
                std::cout << ">> " << statusMsg << "\n";
                ResetConsoleColor();
            }
            std::cout << "\n";

            int endIdx = std::min(totalItems, scrollOffset + maxVisible);
            for (int i = scrollOffset; i < endIdx; ++i) {
                std::string label;
                if (i == 0) {
                    label = "[*] Открыть agy в этой папке";
                } else if (i == 1) {
                    label = "[+] Создать новую папку";
                } else if (hasParent && i == 2) {
                    label = "..  (Назад на уровень вверх)";
                } else {
                    const fs::path& folder = subdirs[i - fixedCount];
                    label = "[DIR] " + WideToUtf8(folder.filename().wstring());
                }

                if (i == selected) {
                    SetConsoleColor(BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
                    std::cout << " > " << label << " ";
                    ResetConsoleColor();
                    std::cout << "\n";
                } else {
                    std::cout << "   " << label << "\n";
                }
            }

            if (totalItems > maxVisible) {
                std::cout << "\n(Показано " << (scrollOffset + 1) << "-" << endIdx
                          << " из " << totalItems << ")\n";
            }

            std::cout << "\nУправление:\n";
            std::cout << "  [Вверх/Вниз] - выбор   [Enter] - открыть / выполнить\n";
            std::cout << "  [O] - открыть agy здесь   [N] - создать папку\n";
            if (hasLastDir) {
                std::cout << "  [L] - открыть agy в последнем месте\n";
            }
            std::cout << "  [Backspace] - вверх   [D] - сменить диск   [Q / Esc] - выход\n";

            KeyAction action = ReadMenuKey();
            statusMsg.clear();

            if (action == KeyAction::Up) {
                selected = (selected - 1 + totalItems) % totalItems;
            } else if (action == KeyAction::Down) {
                selected = (selected + 1) % totalItems;
            } else if (action == KeyAction::Enter) {
                if (selected == 0) {
                    return currentDir;
                } else if (selected == 1) {
                    fs::path created = CreateNewFolderPrompt(currentDir, statusMsg);
                    if (!created.empty() && fs::exists(created)) {
                        currentDir = created;
                    }
                    break; // Refresh directory listing
                } else if (hasParent && selected == 2) {
                    currentDir = currentDir.parent_path();
                    break;
                } else {
                    currentDir = subdirs[selected - fixedCount];
                    break;
                }
            } else if (action == KeyAction::OpenAgy) {
                return currentDir;
            } else if (action == KeyAction::OpenLast && hasLastDir) {
                return lastDir;
            } else if (action == KeyAction::NewFolder) {
                fs::path created = CreateNewFolderPrompt(currentDir, statusMsg);
                if (!created.empty() && fs::exists(created)) {
                    currentDir = created;
                }
                break;
            } else if (action == KeyAction::Back) {
                if (hasParent) {
                    currentDir = currentDir.parent_path();
                    break;
                } else {
                    goBackToDrives = true;
                    return {};
                }
            } else if (action == KeyAction::Drives) {
                goBackToDrives = true;
                return {};
            } else if (action == KeyAction::Quit) {
                quitApp = true;
                return {};
            }
        }
    }
}

} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleTitleW(L"Agy Launcher");

    while (true) {
        DriveChoice drive = ChooseDrive();
        if (drive.cancelled) {
            return 0;
        }

        if (drive.launchImmediately) {
            LaunchAgyInDirectory(drive.path);
            return 0;
        }

        bool goBackToDrives = false;
        bool quitApp = false;
        fs::path chosenDir = BrowseFolder(drive.path, goBackToDrives, quitApp);

        if (quitApp) {
            return 0;
        }
        if (goBackToDrives) {
            continue;
        }
        if (!chosenDir.empty()) {
            LaunchAgyInDirectory(chosenDir);
            return 0;
        }
    }
}
