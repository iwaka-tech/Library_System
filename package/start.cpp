// Малката програма най-горе в готовата папка: „Библиотекари.exe“ и
// „Студенти.exe“. Стартира истинската програма от подпапката „програма“.
//
// Защо я има: истинската програма тръгва само ако до нея са десетките файлове
// на Qt. Така те са прибрани, а в папката се вижда само това, което се отваря.
//
// Ползва само Windows, без Qt - самата тя не бива да зависи от тези файлове.
// PROGRAM (името на истинската програма) се задава в CMakeLists.txt.

#include <windows.h>

#include <string>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    std::wstring self(32768, L'\0'); // най-дългият възможен път
    self.resize(GetModuleFileNameW(nullptr, &self[0], DWORD(self.size())));
    const std::wstring folder = self.substr(0, self.find_last_of(L'\\')) + L"\\програма";
    const std::wstring program = folder + L"\\" + PROGRAM;
    std::wstring command = L"\"" + program + L"\""; // CreateProcessW иска текст, който може да се променя

    STARTUPINFOW start = {};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_FORCEONFEEDBACK; // курсорът показва, че нещо се отваря
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(program.c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &start, &process)) {
        MessageBoxW(nullptr,
                    L"До този файл липсва папката „програма“.\n\n"
                    L"Копирайте цялата папка, а не само файла. Ако е в архив (ZIP), първо я извадете от него. "
                    L"За иконка на работния плот направете пряк път.",
                    L"Библиотека", MB_ICONERROR);
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
