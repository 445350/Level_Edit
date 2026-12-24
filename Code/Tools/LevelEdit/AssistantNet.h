// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_NET_H
#define __ASSISTANT_NET_H

#include <string>
#include <vector>


namespace AssistantNet
{
	std::wstring	Utf8_To_Wide (const std::string &text);
	std::string		Wide_To_Utf8 (const std::wstring &text);
	std::string		Ansi_To_Utf8 (const std::string &text);
	std::string		Utf8_To_Ansi (const std::string &text);
	std::string		Base64 (const std::string &bytes);

	std::string		Settings_Folder (void);

	class HttpSinkClass
	{
	public:
		virtual ~HttpSinkClass (void) {}

		virtual void	On_Data (const char *data, size_t size) = 0;
	};

	class HttpClass
	{
	public:
		HttpClass (void);
		~HttpClass (void);

		bool		Request (const char *method, const std::string &url, const std::vector<std::string> &headers,
							  const std::string &body, int &status, std::string &reply, std::string &error,
							  HttpSinkClass *sink = NULL);

		bool		Was_Stream (void) const				{ return Stream; }
		bool		Connection_Lost (void) const		{ return Lost; }
		int		Retry_After (void) const			{ return RetryAfter; }
		const std::string &	Should_Retry (void) const	{ return ShouldRetry; }
		void		Cancel (void);
		void		Reset_Cancel (void);
		bool		Was_Cancelled (void) const	{ return Cancelled != 0; }

		void		Set_Reply_Timeout (int ms)	{ ReplyTimeout = ms; }

	private:
		void *	Session;
		void *	Active;
		volatile long	Cancelled;
		int		ReplyTimeout;
		bool		Stream;
		bool		Lost;
		int		RetryAfter;
		std::string		ShouldRetry;
		CRITICAL_SECTION	Lock;
	};

	struct SshSettings
	{
		std::string		Login;
		int				Port;
		std::string		KeyFile;
		std::string		RemoteHost;
		int				RemotePort;

		bool operator== (const SshSettings &other) const
		{
			return Login == other.Login && Port == other.Port && KeyFile == other.KeyFile &&
					 RemoteHost == other.RemoteHost && RemotePort == other.RemotePort;
		}
	};

	bool		Ssh_Open (const SshSettings &settings, int &local_port, std::string &error, volatile long *cancel);
	void		Ssh_Close (void);
	bool		Ssh_Is_Open (void);

	bool		Key_Save (const std::string &name, const std::string &key, std::string &error);
	bool		Key_Load (const std::string &name, std::string &key);
	bool		Key_Delete (const std::string &name);
	bool		Key_Exists (const std::string &name);

	bool		Split_Url (const std::string &url, bool &https, std::string &host, int &port, std::string &path);
}


#endif
