#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include "imgui/imgui.h"
#include "ImPos/imgui_positioning.h"
#include "mumble/Mumble.h"
#include "nexus/Nexus.h"

#include "Remote.h"
#include "Version.h"

#include "resource.h"

#include "nlohmann/json.hpp"
using json = nlohmann::json;

namespace ImGui
{
	static bool Tooltip()
	{
		bool hovered = ImGui::IsItemHovered();
		if (hovered)
		{
			ImGui::BeginTooltip();
		}
		return hovered;
	}

	static void TooltipGeneric(const char* fmt, ...)
	{
		if (ImGui::Tooltip())
		{
			ImGui::Text(fmt);
			ImGui::EndTooltip();
		}
	}
}

std::map<unsigned short, std::string> ScancodeLookupTable;

const char* ConvertToUTF8(const char* multibyteStr)
{
	char* utf8Str = nullptr;

	int wideCharCount = MultiByteToWideChar(CP_ACP, 0, multibyteStr, -1, NULL, 0);
	if (wideCharCount > 0)
	{
		wchar_t* wideCharBuff = new wchar_t[wideCharCount];
		MultiByteToWideChar(CP_ACP, 0, multibyteStr, -1, wideCharBuff, wideCharCount);

		int utf8Count = WideCharToMultiByte(CP_UTF8, 0, wideCharBuff, -1, NULL, 0, NULL, NULL);
		if (utf8Count > 0)
		{
			utf8Str = new char[utf8Count];
			WideCharToMultiByte(CP_UTF8, 0, wideCharBuff, -1, utf8Str, utf8Count, NULL, NULL);
		}

		delete[] wideCharBuff;
	}

	return utf8Str;
}

bool operator==(const Keybind_t& lhs, const Keybind_t& rhs)
{
	return	lhs.Key == rhs.Key &&
		lhs.Alt == rhs.Alt &&
		lhs.Ctrl == rhs.Ctrl &&
		lhs.Shift == rhs.Shift;
}

bool operator!=(const Keybind_t& lhs, const Keybind_t& rhs)
{
	return	!(lhs == rhs);
}

std::string KeybindToString(Keybind_t& keybind, bool padded)
{
	if (keybind == Keybind_t{}) { return "(null)"; }

	char* buff = new char[100];
	std::string str;

	if (keybind.Alt)
	{
		GetKeyNameTextA(MapVirtualKeyA(VK_MENU, MAPVK_VK_TO_VSC) << 16, buff, 100);
		str.append(buff);
		str.append(padded ? " + " : "+");
	}

	if (keybind.Ctrl)
	{
		GetKeyNameTextA(MapVirtualKeyA(VK_CONTROL, MAPVK_VK_TO_VSC) << 16, buff, 100);
		str.append(buff);
		str.append(padded ? " + " : "+");
	}

	if (keybind.Shift)
	{
		GetKeyNameTextA(MapVirtualKeyA(VK_SHIFT, MAPVK_VK_TO_VSC) << 16, buff, 100);
		str.append(buff);
		str.append(padded ? " + " : "+");
	}

	HKL hkl = GetKeyboardLayout(0);
	UINT vk = MapVirtualKeyA(keybind.Key, MAPVK_VSC_TO_VK);

	if (vk >= 65 && vk <= 90 || vk >= 48 && vk <= 57)
	{
		GetKeyNameTextA(keybind.Key << 16, buff, 100);
		str.append(buff);
	}
	else
	{
		auto it = ScancodeLookupTable.find(keybind.Key);
		if (it != ScancodeLookupTable.end())
		{
			str.append(it->second);
		}
	}

	delete[] buff;

	std::transform(str.begin(), str.end(), str.begin(), ::toupper);

	// Convert Multibyte encoding to UFT-8 bytes
	const char* multibyte_pointer = str.c_str();
	const char* utf8_bytes = ConvertToUTF8(multibyte_pointer);

	return std::string(utf8_bytes);
}

typedef struct KeystrokeMessageFlags
{
	unsigned RepeatCount : 16;
	unsigned ScanCode : 8;
	unsigned ExtendedFlag : 1;
	unsigned Reserved : 4;
	unsigned ContextCode : 1;
	unsigned PreviousKeyState : 1;
	unsigned TransitionState : 1;

	unsigned short GetScanCode()
	{
		unsigned short ret = ScanCode;

		if (ExtendedFlag)
		{
			ret |= 0xE000;
		}

		return ret;
	}
} KeyLParam;

KeystrokeMessageFlags& LParamToKMF(LPARAM& lp)
{
	return *(KeystrokeMessageFlags*)&lp;
}

LPARAM& KMFToLParam(KeystrokeMessageFlags& kmf)
{
	return *(LPARAM*)&kmf;
}

LPARAM GetLPARAM(uint32_t key, bool down, bool sys)
{
	uint64_t lp;
	lp = down ? 0 : 1; // transition state
	lp = lp << 1;
	lp += down ? 0 : 1; // previous key state
	lp = lp << 1;
	lp += 0; // context code
	lp = lp << 1;
	lp = lp << 4;
	lp = lp << 1;
	lp = lp << 8;
	lp += MapVirtualKeyA(key, MAPVK_VK_TO_VSC);
	lp = lp << 16;
	lp += 1;

	//APIDefs->Log(LOGL_TRACE, std::to_string(lp).c_str());

	return lp;
}

void AddonLoad(AddonAPI_t* aApi);
void AddonUnload();
void ProcessKeybind(const char* aIdentifier, bool aIsRelease);
void AddonRender();
void AddonOptions();
void UpdateGG();

void LoadSettings(std::filesystem::path aPath);
void SaveSettings(std::filesystem::path aPath);

HMODULE hSelf;
AddonDefinition_t AddonDef{};
AddonAPI_t* APIDefs = nullptr;
NexusLinkData_t* NexusLink = nullptr;
Mumble::Data* MumbleLink = nullptr;

std::filesystem::path AddonPath{};
json Settings{};
std::filesystem::path SettingsPath{};
std::mutex Mutex;

bool IsSlashGGButtonVisible = true;
bool IsSlashGGButtonHovered = false;
Texture_t* Button = nullptr;
Texture_t* ButtonHover = nullptr;

// set by the keybind (game's window thread) and the button, sent by UpdateGG (render thread), presses while sending are dropped
std::atomic<bool> DoGG = false;

// UpdateGG does one step per frame, the chat box only opens after the game handled the Enter on its window thread
enum class EGGState
{
	Idle,
	WaitingForChat
};
EGGState GGState = EGGState::Idle;
ULONGLONG GGDeadline = 0;

// mumble only reports the chat box focused a frame or two after the Enter, so this must cover a few frames at low fps
constexpr ULONGLONG CHAT_FOCUS_TIMEOUT_MS = 1000;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
	switch (ul_reason_for_call)
	{
	case DLL_PROCESS_ATTACH: hSelf = hModule; break;
	case DLL_PROCESS_DETACH: break;
	case DLL_THREAD_ATTACH: break;
	case DLL_THREAD_DETACH: break;
	}
	return TRUE;
}

extern "C" __declspec(dllexport) AddonDefinition_t* GetAddonDef()
{
	AddonDef.Signature = 0x36100171;
	AddonDef.APIVersion = NEXUS_API_VERSION;
	AddonDef.Name = "/gg";
	AddonDef.Version.Major = V_MAJOR;
	AddonDef.Version.Minor = V_MINOR;
	AddonDef.Version.Build = V_BUILD;
	AddonDef.Version.Revision = V_REVISION;
	AddonDef.Author = "Raidcore";
	AddonDef.Description = "Lets you GG with a button press.";
	AddonDef.Load = AddonLoad;
	AddonDef.Unload = AddonUnload;
	AddonDef.Flags = AF_None;

	/* not necessary if hosted on Raidcore, but shown anyway for the example also useful as a backup resource */
	AddonDef.Provider = UP_GitHub;
	AddonDef.UpdateLink = REMOTE_URL;

	return &AddonDef;
}

void AddonLoad(AddonAPI_t* aApi)
{
	APIDefs = aApi;
	ImGui::SetCurrentContext((ImGuiContext*)APIDefs->ImguiContext);
	ImGui::SetAllocatorFunctions((void* (*)(size_t, void*))APIDefs->ImguiMalloc, (void(*)(void*, void*))APIDefs->ImguiFree); // on imgui 1.80+

	NexusLink = (NexusLinkData_t*)APIDefs->DataLink_Get("DL_NEXUS_LINK");
	MumbleLink = (Mumble::Data*)APIDefs->DataLink_Get("DL_MUMBLE_LINK");

	APIDefs->GUI_Register(RT_Render, AddonRender);
	APIDefs->GUI_Register(RT_OptionsRender, AddonOptions);

	for (long long i = 0; i < 255; i++)
	{
		KeyLParam key{};
		key.ScanCode = i;
		char* buff = new char[64];
		std::string str;
		GetKeyNameTextA(static_cast<LONG>(KMFToLParam(key)), buff, 64);
		str.append(buff);

		ScancodeLookupTable[key.GetScanCode()] = str;

		key.ExtendedFlag = 1;
		buff = new char[64];
		str = "";
		GetKeyNameTextA(static_cast<LONG>(KMFToLParam(key)), buff, 64);
		str.append(buff);

		ScancodeLookupTable[key.GetScanCode()] = str;

		delete[] buff;
	}

	APIDefs->InputBinds_RegisterWithString("KB_SUDOKU", ProcessKeybind, "CTRL+K");

	AddonPath = APIDefs->Paths_GetAddonDirectory("SlashGG");
	SettingsPath = APIDefs->Paths_GetAddonDirectory("SlashGG/settings.json");
	std::filesystem::create_directory(AddonPath);
	LoadSettings(SettingsPath);
}
void AddonUnload()
{
	APIDefs->GUI_Deregister(AddonOptions);
	APIDefs->GUI_Deregister(AddonRender);

	MumbleLink = nullptr;
	NexusLink = nullptr;
}

void ProcessKeybind(const char* aIdentifier, bool aIsRelease)
{
	if (aIsRelease) { return; }

	if (strcmp(aIdentifier, "KB_SUDOKU") == 0)
	{
		DoGG = true;
		return;
	}
}

void AddonRender()
{
	UpdateGG(); // before the button checks, the keybind also works with the button hidden

	if (!NexusLink || !NexusLink->IsGameplay || !MumbleLink || MumbleLink->Context.IsMapOpen || !IsSlashGGButtonVisible || (MumbleLink->Context.MapType != Mumble::EMapType::Instance))
	{
		return;
	}

	if (ImGui::Begin("Sudoku!", (bool*)0, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground | ImGuiExt::UpdatePosition("Sudoku!")))
	{
		if (!Button || !ButtonHover)
		{
			Button = APIDefs->Textures_GetOrCreateFromResource("ICON_SUDOKU", ICON_SUDOKU, hSelf);
			ButtonHover = APIDefs->Textures_GetOrCreateFromResource("ICON_SUDOKU_HOVER", ICON_SUDOKU_HOVER, hSelf);
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 0.f, 0.f });
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.f, 0.f });

			if (ImGui::ImageButton(IsSlashGGButtonHovered ? ButtonHover->Resource : Button->Resource, ImVec2(40.0f * NexusLink->Scaling, 40.0f * NexusLink->Scaling)))
			{
				DoGG = true;
			}
			IsSlashGGButtonHovered = ImGui::IsItemHovered();
			ImGui::PopStyleColor(3);
			ImGui::PopStyleVar(2);
		}
	}
	ImGuiExt::ContextMenuPosition("SlashGGCtxMenu");

	ImGui::End();
}
void AddonOptions()
{
	if (ImGui::Checkbox("Visible##BTN_SUDOKU_VISIBLE", &IsSlashGGButtonVisible))
	{
		SaveSettings(SettingsPath);
	}

	ImGui::Text("The GG button will only show in instances e.g. Fractals, Raids, Strikes.");
	ImGui::Text("You can right-click the GG button to edit its position.");
}

void SendKey(WORD aVk, bool aDown)
{
	INPUT input{};
	input.type = INPUT_KEYBOARD;
	input.ki.wScan = MapVirtualKey(aVk, MAPVK_VK_TO_VSC);
	input.ki.wVk = aVk;
	input.ki.dwFlags = aDown ? 0 : KEYEVENTF_KEYUP;
	SendInput(1, &input, sizeof(INPUT));
}

void StrokeKey(WORD aVk)
{
	SendKey(aVk, true);
	SendKey(aVk, false);
}

void TypeText(const wchar_t* aText)
{
	for (const wchar_t* c = aText; *c; c++)
	{
		INPUT input[2] = {};
		input[0].type = INPUT_KEYBOARD;
		input[0].ki.wScan = *c;
		input[0].ki.dwFlags = KEYEVENTF_UNICODE;
		input[1] = input[0];
		input[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
		SendInput(ARRAYSIZE(input), input, sizeof(INPUT));
	}
}

void UpdateGG()
{
	if (!MumbleLink) { return; }

	switch (GGState)
	{
	case EGGState::Idle:
		if (!DoGG) { return; }
		if (MumbleLink->Context.IsTextboxFocused || MumbleLink->Context.MapType != Mumble::EMapType::Instance)
		{
			DoGG = false;
			return;
		}
		StrokeKey(VK_RETURN);
		GGDeadline = GetTickCount64() + CHAT_FOCUS_TIMEOUT_MS;
		GGState = EGGState::WaitingForChat;
		return;

	case EGGState::WaitingForChat:
		if (MumbleLink->Context.IsTextboxFocused)
		{
			TypeText(L"/gg");
			StrokeKey(VK_RETURN);
		}
		else if (GetTickCount64() >= GGDeadline)
		{
			APIDefs->Log(LOGL_WARNING, "SlashGG", "/gg was not sent: the chat box did not open.");
		}
		else
		{
			return;
		}
		GGState = EGGState::Idle;
		DoGG = false;
		return;
	}
}

void LoadSettings(std::filesystem::path aPath)
{
	if (!std::filesystem::exists(aPath))
	{
		return;
	}

	Mutex.lock();
	{
		try
		{
			std::ifstream file(aPath);
			Settings = json::parse(file);
			file.close();
		}
		catch (json::parse_error& ex)
		{
			APIDefs->Log(LOGL_WARNING, "Restore Honor", "Settings.json could not be parsed.");
			APIDefs->Log(LOGL_WARNING, "Restore Honor", ex.what());
		}
	}
	Mutex.unlock();

	if (!Settings.is_null())
	{
		if (!Settings["IsVisible"].is_null()) { Settings["IsVisible"].get_to(IsSlashGGButtonVisible); }
	}
}
void SaveSettings(std::filesystem::path aPath)
{
	Settings["IsVisible"] = IsSlashGGButtonVisible;

	Mutex.lock();
	{
		std::ofstream file(aPath);
		file << Settings.dump(1, '\t') << std::endl;
		file.close();
	}
	Mutex.unlock();
}