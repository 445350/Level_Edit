// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <string>

static const DWORD_PTR	LEVELEDIT_CODE		= 0x0078790C;
static const DWORD_PTR	LEVELEDIT_END		= 0x01170000;
static const unsigned char CODE[19] = { 0x6A, 0x40, 0xFF, 0x74, 0x24, 0x0C, 0xFF, 0x74, 0x24, 0x0C, 0xE8, 0xC0, 0xFF, 0xFF, 0xFF, 0x83, 0xC4, 0x0C, 0xC3 };

static unsigned char _Area[0x00E00000];

typedef int				(*COUNT_FUNC) (void);
typedef const char *	(*TEXT_FUNC) (int);

static std::wstring _Output;


static int
Finish (int code, const std::string &text)
{
	HANDLE file = ::CreateFileW (_Output.c_str (), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return 9;
	}
	DWORD written = 0;
	BOOL ok = ::WriteFile (file, text.data (), (DWORD)text.size (), &written, NULL);
	::CloseHandle (file);
	return (ok && written == text.size ()) ? code : 9;
}


static int
Fail (const char *what, DWORD code)
{
	char text[256];
	::sprintf_s (text, "ERROR %lu %s", code, what);
	return Finish (1, text);
}


int WINAPI
wWinMain (HINSTANCE, HINSTANCE, LPWSTR, int)
{
	int count = 0;
	LPWSTR *args = ::CommandLineToArgvW (::GetCommandLineW (), &count);
	if (args == NULL || count != 5) {
		return 2;
	}
	std::wstring scripts = args[1];
	std::wstring scripts2 = args[2];
	std::wstring more = args[3];
	_Output = args[4];
	::SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

	DWORD_PTR start = (DWORD_PTR)_Area;
	if (start > 0x00519000 || start + sizeof (_Area) < LEVELEDIT_END) {
		return Fail ("the reader is not at its address", 0);
	}
	::memcpy ((void *)LEVELEDIT_CODE, CODE, sizeof (CODE));

	*(DWORD *)0x0084CAE0 = 0x00874688;
	*(DWORD *)0x0084DE74 = 0x00874FB8;

	::SetDllDirectoryW (more.c_str ());
	HMODULE second = ::LoadLibraryExW (scripts2.c_str (), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (second == NULL) {
		return Fail ("scripts2.dll", ::GetLastError ());
	}
	if (::GetModuleHandleW (L"scripts2.dll") != second) {
		return Fail ("the second file is not named scripts2.dll", 0);
	}
	HMODULE module = ::LoadLibraryExW (scripts.c_str (), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (module == NULL) {
		return Fail ("scripts.dll", ::GetLastError ());
	}
	COUNT_FUNC get_count = (COUNT_FUNC)::GetProcAddress (module, "Get_Script_Count");
	TEXT_FUNC get_name = (TEXT_FUNC)::GetProcAddress (module, "Get_Script_Name");
	TEXT_FUNC get_params = (TEXT_FUNC)::GetProcAddress (module, "Get_Script_Param_Description");
	if (get_count == NULL || get_name == NULL || get_params == NULL) {
		return Fail ("not a scripts file", 0);
	}

	int total = get_count ();
	char header[32];
	::sprintf_s (header, "OK %d", total);
	std::string text (header, ::strlen (header) + 1);
	COUNT_FUNC get_second_count = (COUNT_FUNC)::GetProcAddress (second, "Get_Script_Count");
	int second_count = (get_second_count != NULL) ? get_second_count () : 0;
	for (int place = 0; place < total; place ++) {
		int index = (second_count > 0 && second_count < total) ? (place + second_count) % total : place;
		const char *name = get_name (index);
		const char *params = get_params (index);
		text += (name != NULL) ? name : "";
		text += '\0';
		text += (params != NULL) ? params : "";
		text += '\0';
	}
	int code = Finish (0, text);

	::TerminateProcess (::GetCurrentProcess (), code);
	return code;
}
