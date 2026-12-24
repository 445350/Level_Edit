// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EXPORT_REPORT_H
#define __EXPORT_REPORT_H

#include <string>
#include <vector>


class ExportReportClass
{
public:
	ExportReportClass (void) : FileCount (0), Bytes (0) {}

	void					Reset (LPCTSTR file);
	void					Set_File (LPCTSTR file)					{ File = file; }

	void					Fail (const std::string &reason);
	bool					Has_Failed (void) const					{ return !Error.empty (); }
	const std::string &	Get_Error (void) const				{ return Error; }

	void					Add_Missing (const std::string &name, const std::string &why);
	bool					Has_Missing (void) const				{ return !Missing.empty (); }

	void					Add_Packed (const std::string &name, const std::string &archive, size_t bytes);

	void					Add_Note (const std::string &text)	{ Notes.push_back (text); }
	void					Set_Written (int files, double bytes)	{ FileCount = files; Bytes = bytes; }

	void					Output (void) const;

	std::string			To_Json (void) const;

	void					Show (void) const;
	static void			Show (const std::vector<ExportReportClass> &reports);

private:
	struct NameStruct
	{
		std::string		Name;
		std::string		Text;
		size_t			Bytes;
	};

	std::string					File;
	std::string					Error;
	std::vector<NameStruct>	Missing;
	std::vector<NameStruct>	Packed;
	std::vector<std::string>	Notes;
	int							FileCount;
	double						Bytes;
};


std::string		Export_Target_Problem (LPCTSTR path);

std::string		Export_Error_Text (DWORD error, LPCTSTR path);


#endif
