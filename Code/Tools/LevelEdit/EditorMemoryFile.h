// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef EDITORMEMORYFILE_H
#define EDITORMEMORYFILE_H

#include "rawfile.h"
#include "ramfile.h"
#include "filemgr.h"
#include <vector>
#include <memory>

class EditorMemoryFileClass
{
public:
	EditorMemoryFileClass (FileClass &source) :
		Source (source)
	{
		if (FileMgrClass::LegacyLookup) {
			return ;
		}
		int size = source.Size ();
		if (size <= 0) {
			return ;
		}
		Bytes.resize (size);
		if (source.Read (&Bytes[0], size) == size) {
			Memory.reset (new RAMFileClass (&Bytes[0], size));
			Memory->Open (FileClass::READ);
		} else {
			Bytes.clear ();
			source.Seek (0, SEEK_SET);
		}
	}

	FileClass *	File (void)	{ return (Memory.get () != NULL) ? (FileClass *)Memory.get () : &Source; }

private:
	FileClass &								Source;
	std::vector<char>						Bytes;
	std::unique_ptr<RAMFileClass>		Memory;
};

#endif
