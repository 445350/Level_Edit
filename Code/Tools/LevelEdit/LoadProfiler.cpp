// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#include "stdafx.h"
#include "loadprofiler.h"
#include <windows.h>
#include <dbghelp.h>
#include <mmsystem.h>
#include <intrin.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

#pragma comment (lib, "winmm.lib")
#pragma comment (lib, "dbghelp.lib")

namespace
{
	const int		MAX_FRAMES			= 64;
	const DWORD		MAX_STACK_COPY		= 1024 * 1024;

	struct MarkStruct
	{
		std::string	Name;
		size_t		FirstSample;
		double		TimeMs;
	};

	HANDLE						_MainThread		= NULL;
	HANDLE						_SamplerThread	= NULL;
	HANDLE						_ReadyEvent		= NULL;
	volatile LONG				_StopFlag		= 0;
	bool							_Running			= false;
	DWORD							_StackBase		= 0;
	std::string					_ReportPath;
	std::vector<DWORD>		_Frames;
	std::vector<size_t>		_SampleStart;
	std::vector<MarkStruct>	_Marks;
	CRITICAL_SECTION			_MarkLock;
	LARGE_INTEGER				_StartTime;
	LARGE_INTEGER				_Frequency;
	unsigned long				_FailedSamples	= 0;
	bool							_eip_only		= false;

	std::vector<unsigned char>	_StackCopy;
	DWORD								_StackCopyAddress	= 0;
	DWORD								_StackCopySize		= 0;

	double Now_Ms (void)
	{
		LARGE_INTEGER now;
		::QueryPerformanceCounter (&now);
		return (double)(now.QuadPart - _StartTime.QuadPart) * 1000.0 / (double)_Frequency.QuadPart;
	}

	bool Safe_Copy (void *dest, const void *src, size_t size)
	{
		__try {
			::memcpy (dest, src, size);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
		return true;
	}

	BOOL CALLBACK Read_Memory (HANDLE process, DWORD64 address, PVOID buffer, DWORD size, LPDWORD read)
	{
		if ((address >= _StackCopyAddress) && (address - _StackCopyAddress < _StackCopySize) &&
			 (size <= _StackCopySize - (DWORD)(address - _StackCopyAddress))) {
			if (!Safe_Copy (buffer, &_StackCopy[(size_t)(address - _StackCopyAddress)], size)) {
				return FALSE;
			}
			if (read != NULL) {
				*read = size;
			}
			return TRUE;
		}
		SIZE_T done = 0;
		BOOL ok = ::ReadProcessMemory (process, (LPCVOID)(DWORD_PTR)address, buffer, size, &done);
		if (read != NULL) {
			*read = (DWORD)done;
		}
		return ok;
	}

	void Take_Sample (void)
	{
		if (::SuspendThread (_MainThread) == (DWORD)-1) {
			_FailedSamples ++;
			return ;
		}

		CONTEXT context;
		::memset (&context, 0, sizeof (context));
		context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
		BOOL got_context = ::GetThreadContext (_MainThread, &context);

		if (_eip_only && got_context) {
			::ResumeThread (_MainThread);
			_SampleStart.push_back (_Frames.size ());
			_Frames.push_back (1);
			_Frames.push_back (context.Eip);
			return ;
		}
		if (got_context) {
			DWORD esp = context.Esp;
			DWORD size = (_StackBase > esp) ? (_StackBase - esp) : 0;
			if (size > MAX_STACK_COPY) {
				size = MAX_STACK_COPY;
			}
			_StackCopyAddress	= esp;
			_StackCopySize		= size;
			if ((size > 0) && !Safe_Copy (&_StackCopy[0], (const void *)(DWORD_PTR)esp, size)) {
				_StackCopySize = 0;
			}
		}
		::ResumeThread (_MainThread);
		if (!got_context) {
			_FailedSamples ++;
			return ;
		}


		STACKFRAME64 frame;
		::memset (&frame, 0, sizeof (frame));
		frame.AddrPC.Offset		= context.Eip;
		frame.AddrPC.Mode			= AddrModeFlat;
		frame.AddrFrame.Offset	= context.Ebp;
		frame.AddrFrame.Mode		= AddrModeFlat;
		frame.AddrStack.Offset	= context.Esp;
		frame.AddrStack.Mode		= AddrModeFlat;

		size_t start = _Frames.size ();
		_Frames.push_back (0);
		DWORD count = 0;
		while (count < MAX_FRAMES) {
			if (!::StackWalk64 (IMAGE_FILE_MACHINE_I386, ::GetCurrentProcess (), _MainThread, &frame, &context,
					Read_Memory, ::SymFunctionTableAccess64, ::SymGetModuleBase64, NULL)) {
				break;
			}
			if (frame.AddrPC.Offset == 0) {
				break;
			}
			_Frames.push_back ((DWORD)frame.AddrPC.Offset);
			count ++;
		}
		_Frames[start] = count;
		_SampleStart.push_back (start);
	}

	DWORD WINAPI Sampler_Thread (LPVOID)
	{
		::SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
		::SymInitialize (::GetCurrentProcess (), NULL, TRUE);

		char exe_path[MAX_PATH] = { 0 };
		::GetModuleFileNameA (NULL, exe_path, MAX_PATH);
		::SymLoadModuleEx (::GetCurrentProcess (), NULL, exe_path, NULL, (DWORD64)(DWORD_PTR)::GetModuleHandle (NULL), 0, NULL, 0);
		_StackCopy.resize (MAX_STACK_COPY);
		::timeBeginPeriod (1);
		::SetThreadPriority (::GetCurrentThread (), THREAD_PRIORITY_TIME_CRITICAL);
		::SetEvent (_ReadyEvent);

		while (::InterlockedCompareExchange (&_StopFlag, 0, 0) == 0) {
			Take_Sample ();
			::Sleep (1);
		}
		::timeEndPeriod (1);
		return 0;
	}

	struct FunctionStruct
	{
		std::string	Name;
		unsigned		Inclusive;
		unsigned		Self;
		FunctionStruct (void) : Inclusive (0), Self (0) {}
	};

	std::string Resolve (DWORD address, std::unordered_map<DWORD, std::string> &cache)
	{
		auto found = cache.find (address);
		if (found != cache.end ()) {
			return found->second;
		}

		std::string name;
		char buffer[sizeof (SYMBOL_INFO) + 512];
		SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
		::memset (buffer, 0, sizeof (buffer));
		symbol->SizeOfStruct	= sizeof (SYMBOL_INFO);
		symbol->MaxNameLen	= 511;
		DWORD64 displacement = 0;
		IMAGEHLP_MODULE64 module;
		::memset (&module, 0, sizeof (module));
		module.SizeOfStruct = sizeof (module);
		::SymGetModuleInfo64 (::GetCurrentProcess (), address, &module);
		if (::SymFromAddr (::GetCurrentProcess (), address, &displacement, symbol)) {
			name = std::string (module.ModuleName) + "!" + symbol->Name;
		} else {
			char text[MAX_PATH + 64];
			char module_name[MAX_PATH] = "?";
			HMODULE owner = NULL;
			if ((module.ModuleName[0] == 0) &&
				 ::GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(UINT_PTR)address, &owner)) {
				::GetModuleFileNameA (owner, module_name, sizeof (module_name));
			} else if (module.ModuleName[0] != 0) {
				::strcpy (module_name, module.ModuleName);
			}
			::sprintf (text, "%s!0x%08X", module_name, (unsigned)address);
			name = text;
		}
		cache[address] = name;
		return name;
	}

	void Write_Report (double elapsed_ms)
	{
		FILE *file = ::fopen (_ReportPath.c_str (), "wt");
		if (file == NULL) {
			return ;
		}

		size_t samples = _SampleStart.size ();
		double ms_per_sample = (samples > 0) ? elapsed_ms / (double)samples : 0;
		::fprintf (file, "Main-thread samples: %u over %.1f ms (%.2f ms per sample), failed %lu\n\n",
			(unsigned)samples, elapsed_ms, ms_per_sample, _FailedSamples);

		::fprintf (file, "Sections (wall clock):\n");
		for (size_t index = 0; index < _Marks.size (); index ++) {
			double end_ms = (index + 1 < _Marks.size ()) ? _Marks[index + 1].TimeMs : elapsed_ms;
			size_t end_sample = (index + 1 < _Marks.size ()) ? _Marks[index + 1].FirstSample : samples;
			::fprintf (file, "  %-40s %9.1f ms  %7u samples\n", _Marks[index].Name.c_str (),
				end_ms - _Marks[index].TimeMs, (unsigned)(end_sample - _Marks[index].FirstSample));
		}
		::fprintf (file, "\n");

		std::unordered_map<DWORD, std::string> cache;
		std::unordered_map<std::string, FunctionStruct> functions;
		std::map<std::string, unsigned> self_paths;
		for (size_t sample = 0; sample < samples; sample ++) {
			size_t start = _SampleStart[sample];
			DWORD count = _Frames[start];
			std::unordered_set<std::string> seen;
			std::string path;
			for (DWORD frame = 0; frame < count; frame ++) {
				std::string name = Resolve (_Frames[start + 1 + frame], cache);
				if (frame == 0) {
					functions[name].Name = name;
					functions[name].Self ++;
				}
				if (frame < 6) {
					path += (frame == 0) ? name : (" <- " + name);
				}
				if (seen.insert (name).second) {
					functions[name].Name = name;
					functions[name].Inclusive ++;
				}
			}
			self_paths[path] ++;
		}

		std::vector<FunctionStruct> list;
		for (auto &entry : functions) {
			list.push_back (entry.second);
		}

		std::sort (list.begin (), list.end (), [] (const FunctionStruct &a, const FunctionStruct &b) { return a.Inclusive > b.Inclusive; });
		::fprintf (file, "Inclusive (time with the function anywhere on the stack), top 150:\n");
		for (size_t index = 0; index < list.size () && index < 150; index ++) {
			::fprintf (file, "  %9.1f ms %5.1f%%  %s\n", list[index].Inclusive * ms_per_sample,
				100.0 * list[index].Inclusive / (double)samples, list[index].Name.c_str ());
		}

		std::sort (list.begin (), list.end (), [] (const FunctionStruct &a, const FunctionStruct &b) { return a.Self > b.Self; });
		::fprintf (file, "\nSelf (time in the function itself), top 80:\n");
		for (size_t index = 0; index < list.size () && index < 80; index ++) {
			::fprintf (file, "  %9.1f ms %5.1f%%  %s\n", list[index].Self * ms_per_sample,
				100.0 * list[index].Self / (double)samples, list[index].Name.c_str ());
		}

		for (size_t mark = 0; mark < _Marks.size (); mark ++) {
			size_t first = _Marks[mark].FirstSample;
			size_t last = (mark + 1 < _Marks.size ()) ? _Marks[mark + 1].FirstSample : samples;
			if (last - first < 15) {
				continue;
			}
			std::unordered_map<std::string, unsigned> section;
			for (size_t sample = first; sample < last; sample ++) {
				size_t start = _SampleStart[sample];
				DWORD count = _Frames[start];
				std::unordered_set<std::string> seen;
				for (DWORD frame = 0; frame < count; frame ++) {
					std::string name = Resolve (_Frames[start + 1 + frame], cache);
					if (seen.insert (name).second) {
						section[name] ++;
					}
				}
			}
			std::vector<std::pair<std::string, unsigned>> ordered (section.begin (), section.end ());
			std::sort (ordered.begin (), ordered.end (), [] (const std::pair<std::string, unsigned> &a, const std::pair<std::string, unsigned> &b) { return a.second > b.second; });
			::fprintf (file, "\nSection ending at \"%s\" (%u samples), inclusive, top 70:\n",
				(mark + 1 < _Marks.size ()) ? _Marks[mark + 1].Name.c_str () : "end", (unsigned)(last - first));
			for (size_t index = 0; index < ordered.size () && index < 70; index ++) {
				::fprintf (file, "  %9.1f ms  %s\n", ordered[index].second * ms_per_sample, ordered[index].first.c_str ());
			}
		}

		std::vector<std::pair<std::string, unsigned>> paths (self_paths.begin (), self_paths.end ());
		std::sort (paths.begin (), paths.end (), [] (const std::pair<std::string, unsigned> &a, const std::pair<std::string, unsigned> &b) { return a.second > b.second; });
		::fprintf (file, "\nHottest stack tops (6 frames), top 60:\n");
		for (size_t index = 0; index < paths.size () && index < 60; index ++) {
			::fprintf (file, "  %9.1f ms  %s\n", paths[index].second * ms_per_sample, paths[index].first.c_str ());
		}
		::fclose (file);
	}
}


void
LoadProfiler::Start (const char *report_path)
{
	if (_Running) {
		return ;
	}

	_ReportPath = report_path;
	char eip_value[8] = { 0 };
	_eip_only = (::GetEnvironmentVariableA ("LOADPROFILER_EIP_ONLY", eip_value, sizeof (eip_value)) > 0) && (eip_value[0] == '1');
	::InitializeCriticalSection (&_MarkLock);
	::QueryPerformanceFrequency (&_Frequency);
	::DuplicateHandle (::GetCurrentProcess (), ::GetCurrentThread (), ::GetCurrentProcess (), &_MainThread,
		THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
	_StackBase = (DWORD)__readfsdword (4);
	_Frames.reserve (8 * 1024 * 1024);
	_SampleStart.reserve (256 * 1024);

	_ReadyEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	_SamplerThread = ::CreateThread (NULL, 0, Sampler_Thread, NULL, 0, NULL);
	::WaitForSingleObject (_ReadyEvent, INFINITE);
	::QueryPerformanceCounter (&_StartTime);
	_Running = true;
	Mark ("start");
}


void
LoadProfiler::Mark (const char *name)
{
	if (!_Running) {
		return ;
	}

	MarkStruct mark;
	mark.Name			= name;
	mark.TimeMs			= Now_Ms ();
	mark.FirstSample	= _SampleStart.size ();
	_Marks.push_back (mark);
}


void
LoadProfiler::Stop (void)
{
	if (!_Running) {
		return ;
	}

	double elapsed_ms = Now_Ms ();
	::InterlockedExchange (&_StopFlag, 1);
	::WaitForSingleObject (_SamplerThread, INFINITE);
	_Running = false;
	Write_Report (elapsed_ms);
	::CloseHandle (_SamplerThread);
	::CloseHandle (_MainThread);
	::CloseHandle (_ReadyEvent);
}


bool
LoadProfiler::Is_Running (void)
{
	return _Running;
}


bool
LoadProfiler::Is_Sampler_Thread (void)
{
	return (_SamplerThread != NULL) && (::GetThreadId (_SamplerThread) == ::GetCurrentThreadId ());
}
