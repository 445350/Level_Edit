// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef LOADPROFILER_H
#define LOADPROFILER_H

namespace LoadProfiler
{
	void	Start (const char *report_path);

	void	Mark (const char *name);

	void	Stop (void);

	bool	Is_Running (void);

	bool	Is_Sampler_Thread (void);
}

#endif
