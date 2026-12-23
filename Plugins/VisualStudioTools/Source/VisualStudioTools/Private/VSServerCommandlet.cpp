// Copyright 2022 (c) Microsoft. All rights reserved.

#include "VSServerCommandlet.h"
#include "VSTestAdapterCommandlet.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectGlobals.h"
#include "VisualStudioTools.h"

#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

#include <chrono>
#include <string>
#include <thread>

static constexpr auto NamedPipeParam = TEXT("NamedPipe");
static constexpr auto KillServerParam = TEXT("KillVSServer");

UVSServerCommandlet::UVSServerCommandlet()
{
	HelpDescription = TEXT("Commandlet for Unreal Engine server mode.");
	HelpUsage = TEXT("<Editor-Cmd.exe> <path_to_uproject> -run=VSServer [-stdout -multiprocess -silent -unattended -AllowStdOutLogVerbosity -NoShaderCompile]");

	HelpParamNames.Add(NamedPipeParam);
	HelpParamDescriptions.Add(TEXT("[Required] The name of the named pipe used to communicate with Visual Studio."));

	HelpParamNames.Add(KillServerParam);
	HelpParamDescriptions.Add(TEXT("[Optional] Quit the server mode commandlet immediately."));
}

void UVSServerCommandlet::ExecuteSubCommandlet(const FString& InServerNamedPipe)
{
	char Buffer[1024] = {};
	DWORD BytesRead = 0;
	std::string Result = "0";

	// Open the named pipe.
	std::wstring PipeName = L"\\\\.\\pipe\\";
	PipeName.append(*InServerNamedPipe);
	HANDLE HPipe = CreateFileW(PipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
	if (HPipe == INVALID_HANDLE_VALUE)
	{
		return;
	}

	ON_SCOPE_EXIT
	{
		if (HPipe != INVALID_HANDLE_VALUE)
		{
			CloseHandle(HPipe);
		}
	};

	DWORD State = 0;
	if (!GetNamedPipeHandleStateW(HPipe, &State, nullptr, nullptr, nullptr, nullptr, 0))
	{
		return;
	}

	// Read data from the named pipe.
	if (!ReadFile(HPipe, Buffer, sizeof(Buffer) - 1, &BytesRead, nullptr) || BytesRead >= sizeof(Buffer))
	{
		return;
	}

	Buffer[BytesRead] = '\0';
	const std::string SubCommandletParamsUtf8(Buffer, BytesRead);
	const FString SubCommandletParams(UTF8_TO_TCHAR(SubCommandletParamsUtf8.c_str()));

	// Determine which sub-commandlet to invoke, and write back result response.
	if (SubCommandletParams.Contains(TEXT("VSTestAdapter")))
	{
		UVSTestAdapterCommandlet* Commandlet = NewObject<UVSTestAdapterCommandlet>();
		try
		{
			const int32 SubCommandletResult = Commandlet->Main(SubCommandletParams);
			Result = (SubCommandletResult == 0) ? "0" : "1";
		}
		catch (const std::exception& Ex)
		{
			UE_LOG(LogVisualStudioTools, Display, TEXT("Exception invoking VSTestAdapter commandlet: %s"), UTF8_TO_TCHAR(Ex.what()));
			Result = "1";
		}
	}
	else if (SubCommandletParams.Contains(TEXT("KillVSServer")))
	{
		// When KillVSServer is passed in, then kill the Unreal Editor process to end server mode.
		DWORD BytesWritten = 0;
		WriteFile(HPipe, Result.c_str(), static_cast<DWORD>(Result.size()), &BytesWritten, nullptr);
		CloseHandle(HPipe);
		HPipe = INVALID_HANDLE_VALUE;
		exit(0);
	}
	else
	{
		// If cannot find which sub-commandlet to run, then return error.
		Result = "1";
	}

	DWORD BytesWritten = 0;
	WriteFile(HPipe, Result.c_str(), static_cast<DWORD>(Result.size()), &BytesWritten, nullptr);
}

int32 UVSServerCommandlet::Main(const FString& ServerParams)
{
	TArray<FString> Tokens;
	TArray<FString> Switches;
	TMap<FString, FString> ParamVals;

	ParseCommandLine(*ServerParams, Tokens, Switches, ParamVals);
	if (ParamVals.Contains(NamedPipeParam))
	{
		const FString ServerNamedPipe = ParamVals[NamedPipeParam];

		// Infinite loop that listens to requests every second.
		while (true)
		{
			std::this_thread::sleep_for(std::chrono::seconds(1));
			ExecuteSubCommandlet(ServerNamedPipe);
		}
	}
	else
	{
		UE_LOG(LogVisualStudioTools, Display, TEXT("Missing named pipe parameter."));
	}

	return 1;
}
