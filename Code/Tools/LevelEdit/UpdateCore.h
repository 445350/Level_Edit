// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __UPDATE_CORE_H
#define __UPDATE_CORE_H

#include <windows.h>
#include <string>
#include <vector>


namespace UpdateCore
{
	struct KeyStruct
	{
		const char *	Name;
		const char *	PublicKey;
	};

	struct FileStruct
	{
		std::string		Path;
		std::string		Sha256;
		unsigned int	Size;
	};

	struct ReleaseStruct
	{
		std::string					Version;
		std::string					Released;
		std::string					Notes;
		std::vector<FileStruct>	Files;
	};

	class ProgressClass
	{
	public:
		ProgressClass (void);
		~ProgressClass (void);

		void				Reset (void);
		void				Cancel (void);
		bool				Is_Cancelled (void) const	{ return Cancelled != 0; }

		volatile LONG	Done;
		volatile LONG	Total;

		bool				Begin_Request (void *request);
		void				End_Request (void *request);

	private:
		volatile LONG		Cancelled;
		void *				Active;
		CRITICAL_SECTION	Lock;
	};

	bool		Is_Version (const std::string &text);
	bool		Is_Newer (const std::string &candidate, const std::string &current);

	bool		Is_Safe_Path (const std::string &path);

	std::string	Sha256_Hex (const void *data, size_t size);
	bool		Sha256_File (const std::string &path, std::string &hex);

	bool		Read_Release (const std::string &envelope, const KeyStruct *keys, int key_count,
					ReleaseStruct &release, std::string &error);

	bool		Download (const std::string &url, const char *user_agent, size_t max_size, ProgressClass &progress,
					int &status, std::string &reply, std::string &error);

	bool		Check (const std::string &address, const char *user_agent, const KeyStruct *keys, int key_count,
					ProgressClass &progress, bool &found, ReleaseStruct &release, std::string &error);

	class InstallerClass
	{
	public:
		InstallerClass (const std::string &exe_path);
		~InstallerClass (void);

		bool			Lock (void);
		void			Unlock (void);

		bool			Stage (const std::string &address, const char *user_agent, const ReleaseStruct &release,
							const std::string &from_version, ProgressClass &progress, std::string &error);

		bool			Install (std::string &error);

		void			Discard (void);

		enum LEFTOVER { NOTHING = 0, UPDATED, UNDONE, PENDING };
		LEFTOVER		Clean_Up (const std::string &backup_folder, std::string &version);

	private:
		std::string	Target (const std::string &path) const;
		bool			Write_State (const char *state);
		bool			Read_State (std::string &state);
		void			Undo (void);

		std::string					ExePath;
		std::string					Folder;
		std::string					StatePath;
		std::string					Version;
		std::string					FromVersion;
		std::vector<FileStruct>	Files;
		HANDLE						Mutex;
	};

	std::string	Quote_Argument (const std::string &text);
}

#endif
