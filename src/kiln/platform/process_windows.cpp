#include <windows.h>

#include "kiln/platform/process.h"

namespace kiln {
namespace {

// Programs split their command line themselves, by the rules of CommandLineToArgvW.
void add_word(std::wstring& line, const std::wstring& word) {
    if (!line.empty()) line += L' ';
    line += L'"';
    size_t backslashes = 0;
    for (const wchar_t letter : word) {
        if (letter == L'\\') {
            ++backslashes;
            continue;
        }
        line.append(letter == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        line += letter;
    }
    line.append(backslashes * 2, L'\\');
    line += L'"';
}

}  // namespace

Result<int> run_program(const std::filesystem::path& program,
                        const std::vector<std::string>& arguments,
                        const std::filesystem::path& output) {
    std::wstring line;
    add_word(line, program.wstring());
    for (const std::string& argument : arguments) {
        const std::u8string text(argument.begin(), argument.end());
        add_word(line, std::filesystem::path(text).wstring());
    }
    SECURITY_ATTRIBUTES inherited = {sizeof(inherited), nullptr, TRUE};
    const HANDLE file = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherited,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return Error{"cannot write this file", "", output.string()};
    STARTUPINFOW start = {};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = file;
    start.hStdError = file;
    PROCESS_INFORMATION process = {};
    const BOOL is_started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                                           CREATE_NO_WINDOW, nullptr, nullptr, &start, &process);
    const DWORD problem = GetLastError();
    CloseHandle(file);
    if (!is_started) {
        return Error{"cannot start this program: error " + std::to_string(problem), "",
                     program.string()};
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

}  // namespace kiln
