// Copyright 2024-26 Amit Kumar Mehar. All Rights Reserved.

#include "SImGuiWidgets.h"

#include "Misc/App.h"
#include "Widgets/SWindow.h"
#include "Styling/StyleColors.h"
#include "Application/ThrottleManager.h"
#include "Framework/Application/SlateApplication.h"

#include "ImGuiSubsystem.h"
#include "Utils/ImGuiInputs.inl"
#include "Utils/ImGuiDrawing.inl"
#include "Utils/ImGuiViewport.inl"
#include "Utils/ImGuiPlatform.inl"

#ifdef WITH_NET_IMGUI
#define NETIMGUI_IMPLEMENTATION
#include "NetImgui_Api.h"

static TAutoConsoleVariable<int32> CVarNetImGuiPort(
	TEXT("imgui.NetImGuiPort"),
	INDEX_NONE,
	TEXT("NetImGui host port override"),
	ECVF_ReadOnly);

static int32 GetNetImGuiPort()
{
	int32 Port = CVarNetImGuiPort.GetValueOnGameThread();
	if (Port == INDEX_NONE)
	{
		static TOptional<int32> CommandlineOverride;
		if (!CommandlineOverride.IsSet())
		{
			if (FParse::Value(FCommandLine::Get(), TEXT("-NetImGuiPort="), Port))
			{
				CommandlineOverride = Port;
			}
			else
			{
				CommandlineOverride = INDEX_NONE;
			}
		}
		Port = CommandlineOverride.GetValue();
	}
	return Port;
}

static const char* GetNetImGuiClientName()
{
	static FAnsiString ClientName = TCHAR_TO_UTF8(*FString::Printf(TEXT("%s"), FApp::GetProjectName()));
	return *ClientName;
}
#endif

TAutoConsoleVariable<int32> CVarImGuiTheme(
	TEXT("imgui.Theme"),
	3,
	TEXT("ImGui widget theme\n")
	TEXT(" 0: Dark theme\n")
	TEXT(" 1: Light theme\n")
	TEXT(" 2: Classic theme\n")
	TEXT(" 3: Unreal theme (default)\n"),
	ECVF_Default);

void SImGuiWidgetBase::Construct(const FArguments& InArgs)
{
	UImGuiSubsystem* ImGuiSubsystem = UImGuiSubsystem::Get();

	m_ImGuiContext = ImGui::CreateContext(ImGuiSubsystem->GetSharedFontAtlas());
	m_ImPlotContext = ImPlot::CreateContext();
	m_WidgetDrawers[0] = MakeShared<ImGuiUtils::FWidgetDrawer>();
	m_WidgetDrawers[1] = MakeShared<ImGuiUtils::FWidgetDrawer>();

	m_TickContext = MakeUnique<FImGuiTickContext>();
	m_TickContext->ImguiContext = m_ImGuiContext;
	m_TickContext->ImplotContext = m_ImPlotContext;
	m_TickContext->SlateColorsVec4 = &m_SlateColorsVec4;
	m_TickContext->SlateColorsU32 = &m_SlateColorsU32;
	FImGuiTickContext::SetTickContextUserData(m_ImGuiContext, m_TickContext.Get());

	if (InArgs._ConfigFileName && FCStringAnsi::Strlen(InArgs._ConfigFileName) > 2)
	{
		// sanitize filename
		FAnsiString FileName = InArgs._ConfigFileName;
		FileName.RemoveSpacesInline();

		m_ConfigFilePath = FAnsiString::Printf("%s/%s.ini", ImGuiSubsystem->GetIniDirectoryPath(), *FileName);
	}

	FImGuiTickScope TickScope{ m_TickContext.Get() };

	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.IniFilename = m_ConfigFilePath.IsEmpty() ? nullptr : *m_ConfigFilePath;

	IO.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	IO.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
	IO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

	IO.BackendFlags |= ImGuiBackendFlags_HasGamepad;
	IO.BackendFlags |= ImGuiBackendFlags_HasSetMousePos;
	IO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	IO.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
	IO.BackendPlatformName = "Unreal Engine";
#ifdef IMGUI_USE_NATIVE_RENDERER
	IO.BackendRendererName = "Native Renderer";
#else
	IO.BackendRendererName = "Slate Renderer";
#endif

	if (InArgs._bEnableViewports && FSlateApplication::IsInitialized() && FPlatformProperties::SupportsWindowedMode())
	{
		IO.ConfigFlags  |= ImGuiConfigFlags_ViewportsEnable;
		IO.BackendFlags |= ImGuiBackendFlags_RendererHasViewports;
		IO.BackendFlags |= ImGuiBackendFlags_PlatformHasViewports;
	}

	ImGuiPlatformIO& PlatformIO = ImGui::GetPlatformIO();

#ifdef IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS
	PlatformIO.Platform_ClipboardUserData = &ClipboardText;
	PlatformIO.Platform_GetClipboardTextFn = ImGuiUtils::UnrealPlatform_GetClipboardText;
	PlatformIO.Platform_SetClipboardTextFn = ImGuiUtils::UnrealPlatform_SetClipboardText;
#endif

#ifdef IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
	PlatformIO.Platform_OpenInShellFn = ImGuiUtils::UnrealPlatform_OpenInShell;
#endif

	PlatformIO.DrawCallback_ResetRenderState = ImDrawCallback_ResetRenderState;
	PlatformIO.DrawCallback_SetSamplerNearest = ImDrawCallback_SetSamplerStatePoint;
	// NOTE: This just disables the point sampler override, actual sampler state comes from the texture (doesn't have to be linear)
	PlatformIO.DrawCallback_SetSamplerLinear = ImDrawCallback_ResetSamplerState;

	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	if (DisplayMetrics.MonitorInfo.IsEmpty())
	{
		ImGuiPlatformMonitor PlatformMonitor;
		PlatformMonitor.MainPos = ImVec2(0.f, 0.f);
		PlatformMonitor.MainSize = ImVec2(DisplayMetrics.PrimaryDisplayWidth, DisplayMetrics.PrimaryDisplayHeight);
		PlatformMonitor.WorkPos = ImVec2(DisplayMetrics.PrimaryDisplayWorkAreaRect.Left, DisplayMetrics.PrimaryDisplayWorkAreaRect.Top);
		PlatformMonitor.WorkSize = ImVec2(DisplayMetrics.PrimaryDisplayWorkAreaRect.Right - DisplayMetrics.PrimaryDisplayWorkAreaRect.Left, DisplayMetrics.PrimaryDisplayWorkAreaRect.Bottom - DisplayMetrics.PrimaryDisplayWorkAreaRect.Top);
		PlatformMonitor.DpiScale = 1.f;
		PlatformMonitor.PlatformHandle = nullptr;

		PlatformIO.Monitors.push_back(PlatformMonitor);
	}
	else
	{
		for (const FMonitorInfo& MonitorInfo : DisplayMetrics.MonitorInfo)
		{
			ImGuiPlatformMonitor PlatformMonitor;
			PlatformMonitor.MainPos = ImVec2((float)MonitorInfo.DisplayRect.Left, (float)MonitorInfo.DisplayRect.Top);
			PlatformMonitor.MainSize = ImVec2((float)(MonitorInfo.DisplayRect.Right - MonitorInfo.DisplayRect.Left), (float)(MonitorInfo.DisplayRect.Bottom - MonitorInfo.DisplayRect.Top));
			PlatformMonitor.WorkPos = ImVec2((float)MonitorInfo.WorkArea.Left, (float)MonitorInfo.WorkArea.Top);
			PlatformMonitor.WorkSize = ImVec2((float)(MonitorInfo.WorkArea.Right - MonitorInfo.WorkArea.Left), (float)(MonitorInfo.WorkArea.Bottom - MonitorInfo.WorkArea.Top));
			PlatformMonitor.DpiScale = (float)MonitorInfo.DPI / 96.f;
			PlatformMonitor.PlatformHandle = nullptr;

			if (MonitorInfo.bIsPrimary)
			{
				PlatformIO.Monitors.push_front(PlatformMonitor);
			}
			else
			{
				PlatformIO.Monitors.push_back(PlatformMonitor);
			}
		}
	}

	// viewport setup
	if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) > 0)
	{
		PlatformIO.Platform_CreateWindow		= ImGuiUtils::UnrealPlatform_CreateWindow;
		PlatformIO.Platform_DestroyWindow		= ImGuiUtils::UnrealPlatform_DestroyWindow;
		PlatformIO.Platform_SetWindowPos		= ImGuiUtils::UnrealPlatform_SetWindowPosition;
		PlatformIO.Platform_GetWindowPos		= ImGuiUtils::UnrealPlatform_GetWindowPosition;
		PlatformIO.Platform_SetWindowSize		= ImGuiUtils::UnrealPlatform_SetWindowSize;
		PlatformIO.Platform_GetWindowSize		= ImGuiUtils::UnrealPlatform_GetWindowSize;
		PlatformIO.Platform_SetWindowTitle		= ImGuiUtils::UnrealPlatform_SetWindowTitle;
		PlatformIO.Platform_ShowWindow			= ImGuiUtils::UnrealPlatform_ShowWindow;
		PlatformIO.Platform_SetWindowFocus		= ImGuiUtils::UnrealPlatform_SetWindowFocus;
		PlatformIO.Platform_GetWindowFocus		= ImGuiUtils::UnrealPlatform_GetWindowFocus;
		PlatformIO.Platform_GetWindowMinimized	= ImGuiUtils::UnrealPlatform_GetWindowMinimized;
		PlatformIO.Platform_SetWindowAlpha		= ImGuiUtils::UnrealPlatform_SetWindowAlpha;
		PlatformIO.Platform_UpdateWindow		= ImGuiUtils::UnrealPlatform_UpdateWindow;
		PlatformIO.Platform_RenderWindow		= ImGuiUtils::UnrealPlatform_RenderWindow;
		PlatformIO.Platform_OnChangedViewport	= nullptr;

		ImGuiUtils::FImGuiViewportData* MainViewportData = IM_NEW(ImGuiUtils::FImGuiViewportData)();
		MainViewportData->ViewportWindow = nullptr;
		MainViewportData->ViewportWidget = nullptr;
		MainViewportData->ParentWindow = InArgs._MainViewportWindow;
		MainViewportData->MainViewportWidget = StaticCastWeakPtr<SImGuiWidgetBase>(AsShared().ToWeakPtr());

		ImGuiViewport* MainViewport = ImGui::GetMainViewport();
		MainViewport->PlatformUserData = MainViewportData;
	}

	static auto CVarTheme = IConsoleManager::Get().FindConsoleVariable(TEXT("imgui.Theme"));
	if (ensure(CVarTheme))
	{
		CVarTheme->OnChangedDelegate().AddSPLambda(this, [this](IConsoleVariable* Var) { ApplyTheme(); });
	}
	ApplyTheme();

#ifdef WITH_NET_IMGUI
	NetImgui::Startup();

	int32 NetImGuiPort = GetNetImGuiPort();
	if (NetImGuiPort != INDEX_NONE)
	{
		NetImgui::ConnectFromApp(GetNetImGuiClientName(), NetImGuiPort);
	}
#endif
}

SImGuiWidgetBase::~SImGuiWidgetBase()
{
	// cleanup references to this widget
	{
		FImGuiTickScope TickScope{ m_TickContext.Get() };

		static auto CVarTheme = IConsoleManager::Get().FindConsoleVariable(TEXT("imgui.Theme"));
		if (CVarTheme)
		{
			CVarTheme->OnChangedDelegate().RemoveAll(this);
		}

#ifdef WITH_NET_IMGUI
		NetImgui::Shutdown();
#endif

		ImGuiIO& IO = m_ImGuiContext->IO;
		FImGuiTickContext::SetTickContextUserData(m_ImGuiContext, nullptr);

		// duplicate of context shutdown operation as we clear the IniFilename here
		if (m_ImGuiContext->SettingsLoaded && IO.IniFilename)
		{
			ImGui::SaveIniSettingsToDisk(IO.IniFilename);
		}
		IO.IniFilename = nullptr;

		ImGuiPlatformIO& PlatformIO = ImGui::GetPlatformIO();
		PlatformIO.Platform_ClipboardUserData = nullptr;

		// probably don't need to defer delete this
		ImPlot::DestroyContext(m_ImPlotContext);
		m_ImPlotContext = nullptr;
	}

	// NOTE: widget drawers should be queued before context
	ImGuiUtils::DeferredDeletionQueue.DeferredDeleteObjects(MoveTemp(m_WidgetDrawers[0]), MoveTemp(m_WidgetDrawers[1]), m_ImGuiContext);
	m_ImGuiContext = nullptr;
}

void SImGuiWidgetBase::ApplyTheme()
{
	// always initialize Slate colors
	m_SlateColorsVec4.SetNum((uint32)EStyleColor::MAX);
	m_SlateColorsU32.SetNum((uint32)EStyleColor::MAX);
	for (uint32 ColorId = 0; ColorId < (uint32)EStyleColor::MAX; ++ColorId)
	{
		m_SlateColorsU32[ColorId] = FSlateColor((EStyleColor)ColorId).GetSpecifiedColor().ToFColorSRGB().DWColor();
		m_SlateColorsVec4[ColorId] = BitCast<FLinearColor>(ImColor(m_SlateColorsU32[ColorId]));
	}

	ImGuiStyle& Style = (m_ImGuiContext->Style = ImGuiStyle());
	if (CVarImGuiTheme.GetValueOnAnyThread() == 3)
	{
		ImGui::StyleColorsDark(&Style);

		Style.GrabRounding = 3.f;
		Style.FrameRounding = 3.f;
		Style.ScrollbarSize = 12.f;
		Style.FrameBorderSize = 1.f;
		Style.ScrollbarRounding = 8.f;
		Style.TabBarOverlineSize = 2.f;				// NOTE: +1px as window border occludes 1px (not noticeable in default themes as they use translucent border color)
		Style.SelectableRounding = 0.f;				// Unreal prefers sharp corners with rounded nav cursor (that  will require ImGui mod)
		Style.FramePadding = ImVec2(4.f, 4.f);
		Style.ButtonTextAlign = ImVec2(0.5f, 0.5f); // NOTE: Slate prefers Left aligned

		Style.Colors[ImGuiCol_TitleBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Title]);
		Style.Colors[ImGuiCol_TitleBgActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Title]);
		Style.Colors[ImGuiCol_TitleBgCollapsed] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Title]) * ImVec4(1.f, 1.f, 1.f, 0.75f);
		Style.Colors[ImGuiCol_Tab] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Title]);
		Style.Colors[ImGuiCol_TabDimmed] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Title]);
		Style.Colors[ImGuiCol_TabSelected] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Panel]);
		Style.Colors[ImGuiCol_TabDimmedSelected] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Panel]);
		Style.Colors[ImGuiCol_TabHovered] = ImColor(0xFF212121);
		Style.Colors[ImGuiCol_TabSelectedOverline] = ImColor(m_SlateColorsU32[(uint32)EStyleColor::Primary]);
		Style.Colors[ImGuiCol_TabDimmedSelectedOverline] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary] * FLinearColor(1.f, 1.f, 1.f, 0.5f));
		Style.Colors[ImGuiCol_DockingPreview] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary] * FLinearColor(1.f, 1.f, 1.f, 0.5f));
		Style.Colors[ImGuiCol_MenuBarBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Recessed]);

		Style.Colors[ImGuiCol_WindowBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Panel]) * ImVec4(1.f, 1.f, 1.f, 0.98f);
		Style.Colors[ImGuiCol_PopupBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Panel]) * ImVec4(1.f, 1.f, 1.f, 0.98f);
		Style.Colors[ImGuiCol_FrameBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Input]);
		Style.Colors[ImGuiCol_FrameBgActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Input]);
		Style.Colors[ImGuiCol_FrameBgHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Input]);
		Style.Colors[ImGuiCol_Header] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Secondary]);
		Style.Colors[ImGuiCol_HeaderActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Header]);
		Style.Colors[ImGuiCol_HeaderHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Hover]);
		Style.Colors[ImGuiCol_Button] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Secondary]);
		Style.Colors[ImGuiCol_ButtonActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Header]);
		Style.Colors[ImGuiCol_ButtonHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Hover]);
		Style.Colors[ImGuiCol_SliderGrab] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Secondary]);
		Style.Colors[ImGuiCol_SliderGrabActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Header]);
		Style.Colors[ImGuiCol_CheckMark] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]);
		Style.Colors[ImGuiCol_CheckboxSelectedBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Input]);
		Style.Colors[ImGuiCol_TextSelectedBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Highlight]);
		Style.Colors[ImGuiCol_NavCursor] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]);
		Style.Colors[ImGuiCol_Border] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::InputOutline]);
		Style.Colors[ImGuiCol_TableHeaderBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Header]);
		Style.Colors[ImGuiCol_TableRowBg] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Recessed]);
		Style.Colors[ImGuiCol_TableRowBgAlt] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Background]);
		Style.Colors[ImGuiCol_ScrollbarBg] = ImColor(0);
		Style.Colors[ImGuiCol_ScrollbarGrab] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Hover]);
		Style.Colors[ImGuiCol_ScrollbarGrabActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Hover2]);
		Style.Colors[ImGuiCol_ScrollbarGrabHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Hover2]);
		Style.Colors[ImGuiCol_Separator] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::InputOutline]);
		Style.Colors[ImGuiCol_SeparatorActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]);
		Style.Colors[ImGuiCol_SeparatorHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]);
		Style.Colors[ImGuiCol_ResizeGrip] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]) * ImVec4(1.f, 1.f, 1.f, 0.5f);
		Style.Colors[ImGuiCol_ResizeGripActive] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]) * ImVec4(1.f, 1.f, 1.f, 0.95f);
		Style.Colors[ImGuiCol_ResizeGripHovered] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::Primary]) * ImVec4(1.f, 1.f, 1.f, 0.75f);
		Style.Colors[ImGuiCol_Text] = BitCast<ImVec4>(m_SlateColorsVec4[(uint32)EStyleColor::ForegroundHover]);
	}
	else
	{
		switch (CVarImGuiTheme.GetValueOnAnyThread())
		{
		default: ensureAlwaysMsgf(false, TEXT("ImGui theme not handled!"));
		case 0: ImGui::StyleColorsDark(&Style); break;
		case 1: ImGui::StyleColorsLight(&Style); break;
		case 2: ImGui::StyleColorsClassic(&Style); break;
		}
	}

	// restore widget state
	Style.FontScaleMain = m_WindowScale;
}

void SImGuiWidgetBase::BeginImGuiFrame(const FGeometry& WidgetGeometry)
{
	// NOTE: atm only module code calls this, so we can assume tick context is valid!
	check(m_ImGuiContext == ImGui::GetCurrentContext());

	if (m_ImGuiContext->WithinFrameScope)
	{
		return;
	}

	//ApplyTheme(); DEBUG, TODO: bind to theme changed events

	TSharedPtr<FDragDropOperation> CurrentDragDropOperation = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetDragDroppingContent() : nullptr;
	if (LastDragDropOperation.IsValid() && !CurrentDragDropOperation.IsValid())
	{
		m_TickContext->bDragDropOperationReleasedThisFrame = true;
		m_TickContext->DragDropOperation = LastDragDropOperation;
	}
	else
	{
		m_TickContext->bDragDropOperationReleasedThisFrame = false;
		m_TickContext->DragDropOperation = MoveTemp(CurrentDragDropOperation);
	}
	LastDragDropOperation.Reset();

	{
		ImGuiIO& IO = m_ImGuiContext->IO;

		FVector2f WidgetSize = WidgetGeometry.GetAbsoluteSize();
		IO.DisplaySize = ImVec2(WidgetSize.X, WidgetSize.Y);
		IO.DeltaTime = FApp::GetDeltaTime();

		ImGui::NewFrame();

		if (m_TickContext->DragDropOperation.IsValid() && m_IsDragOverActive)
		{
			// disable widgets from reacting to mouse events (hover/tooltips etc)
			ImGui::SetActiveID(-1, nullptr);
		}
	}

#ifdef WITH_NET_IMGUI
	m_TickContext->bIsDrawingRemotely = NetImgui::IsConnected();
#else
	m_TickContext->bIsDrawingRemotely = false;
#endif
}

void SImGuiWidgetBase::EndImGuiFrame()
{
	// NOTE: atm only module code calls this, so we can assume tick context is valid!
	check(m_ImGuiContext == ImGui::GetCurrentContext());

	if (!m_ImGuiContext->WithinFrameScope)
	{
		return;
	}

	if (!FApp::CanEverRender())
	{
		// slate widget doesn't process OnPaint/Tick logic when running headless

		BeginImGuiFrame(GetCachedGeometry());
		TickImGuiInternal(m_TickContext.Get());

		ImGui::Render();

		// just need to update the textures here.
		UImGuiSubsystem* ImGuiSubsystem = UImGuiSubsystem::Get();
		ImGuiSubsystem->UpdateFontAtlasTextures(ImGui::GetDrawData()->Textures->Data, ImGui::GetDrawData()->Textures->Size);
	}
	else
	{
		// the widget was not rendered this frame
		ImGui::EndFrame();
	}

	if ((m_ImGuiContext->IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) > 0)
	{
		ImGuiUtils::UnrealPlatform_UpdateWindow(ImGui::GetMainViewport());
		ImGui::UpdatePlatformWindows();
	}

	// NOTE: probably no point updating here as the widget is not rendered/visible.
	// m_CachedImGuiCursor = ImGui::GetMouseCursor();
}

void SImGuiWidgetBase::Tick(const FGeometry& WidgetGeometry, const double CurrentTime, const float DeltaTime)
{
	DECLARE_SCOPE_CYCLE_COUNTER(TEXT("Tick Widget"), STAT_ImGui_TickWidget, STATGROUP_ImGui);

	Super::Tick(WidgetGeometry, CurrentTime, DeltaTime);

	FImGuiTickScope TickScope{ m_TickContext.Get() };

	BeginImGuiFrame(WidgetGeometry);

	TickImGuiInternal(m_TickContext.Get());
}

int32 SImGuiWidgetBase::OnPaint(const FPaintArgs& Args, const FGeometry& WidgetGeometry, const FSlateRect& ClippingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	DECLARE_SCOPE_CYCLE_COUNTER(TEXT("Render Widget [GT]"), STAT_ImGui_RenderWidget_GT, STATGROUP_ImGui);

	if (!m_ImGuiContext->WithinFrameScope)
	{
		return LayerId;
	}

	FImGuiTickScope TickScope{ m_TickContext.Get() };

	ImGuiIO& IO = m_ImGuiContext->IO;

	ImGui::Render();

	if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) > 0)
	{
		ImGuiUtils::UnrealPlatform_UpdateWindow(ImGui::GetMainViewport());
		ImGui::UpdatePlatformWindows();
	}

#if IMGUI_ALLOW_LOCAL_DRAWING
	TSharedPtr<ImGuiUtils::FWidgetDrawer> WidgetDrawer = m_WidgetDrawers[ImGui::GetFrameCount() & 0x1];
	if (WidgetDrawer->SetDrawData(ImGui::GetDrawData(), ImGui::GetTime(), WidgetGeometry.GetRenderBoundingRect().GetTopLeft2f()))
	{
		OutDrawElements.PushClip(FSlateClippingZone{ ClippingRect });
		ImGuiUtils::FWidgetDrawer::AddDrawElement(OutDrawElements, WidgetGeometry, LayerId, WidgetDrawer);
		OutDrawElements.PopClip();
	}
#endif //#if IMGUI_ALLOW_LOCAL_DRAWING

	if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) > 0)
	{
		ImGuiViewport* MainViewport = ImGui::GetMainViewport();
		ImGuiUtils::FImGuiViewportData* ViewportData = (ImGuiUtils::FImGuiViewportData*)MainViewport->PlatformUserData;

		// TODO: maybe find a better way to detect window docking operations? This is not expensive, just a bit ugly!
		TSharedPtr<SWindow> PreviousParentWindow = ViewportData->ParentWindow.Pin();
		TSharedPtr<SWindow> CurrentParentWindow = FSlateApplication::Get().FindWidgetWindow(AsShared());
		if (ViewportData && (!PreviousParentWindow || (PreviousParentWindow != CurrentParentWindow)))
		{
			ViewportData->ParentWindow = CurrentParentWindow;
			ViewportData->bInvalidateManagedViewportWindows = true;
		}

		if (!m_TickContext->bIsDrawingRemotely)
		{
			ImGui::RenderPlatformWindowsDefault();
		}

		if (ViewportData)
		{
			ViewportData->bInvalidateManagedViewportWindows = false;
		}
	}

#if WITH_EDITOR
	m_LastPaintFrameCounter = GFrameCounter;
#endif

	m_CachedImGuiCursor = ImGui::GetMouseCursor();

	if (IO.WantSetMousePos)
	{
		TSharedPtr<ICursor> SlateCursor = FSlateApplication::Get().GetPlatformCursor();
		if (SlateCursor)
		{
			FVector2f MousePosition = FVector2f(IO.MousePos.x, IO.MousePos.y);
			if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) == 0)
			{
				MousePosition = WidgetGeometry.AbsoluteToLocal(MousePosition);
			}
			SlateCursor->SetPosition(MousePosition.X, MousePosition.Y);
		}
	}

	return LayerId;
}

#pragma region SLATE_INPUT
FReply SImGuiWidgetBase::OnFocusReceived(const FGeometry& MyGeometry, const FFocusEvent& InFocusEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddFocusEvent(true);
	return FReply::Handled();
}

void SImGuiWidgetBase::OnFocusLost(const FFocusEvent& InFocusEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddFocusEvent(false);
}

void SImGuiWidgetBase::AddKeyEvent(ImGuiIO& IO, FKeyEvent KeyEvent, bool IsDown)
{
	const ImGuiKey ImGuiKey = ImGuiUtils::UnrealToImGuiKey(KeyEvent.GetKey().GetFName());
	if (ImGuiKey != ImGuiKey_None)
	{
		IO.AddKeyEvent(ImGuiKey, IsDown);
	}

	IO.AddKeyEvent(ImGuiMod_Shift, KeyEvent.GetModifierKeys().IsShiftDown());
	IO.AddKeyEvent(ImGuiMod_Ctrl, KeyEvent.GetModifierKeys().IsControlDown());
	IO.AddKeyEvent(ImGuiMod_Alt, KeyEvent.GetModifierKeys().IsAltDown());
}

FReply SImGuiWidgetBase::OnKeyChar(const FGeometry& WidgetGeometry, const FCharacterEvent& CharacterEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddInputCharacterUTF16(CharacterEvent.GetCharacter());
	return IO.WantTextInput ? FReply::Handled() : FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnKeyDown(const FGeometry& WidgetGeometry, const FKeyEvent& KeyEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	// don't consume console key event as this will block the debug console from opening
	if (!IO.WantTextInput && KeyEvent.GetKey() == EKeys::Tilde)
	{
		return FReply::Unhandled();
	}

	AddKeyEvent(IO, KeyEvent, true);
	return IO.WantCaptureKeyboard ? FReply::Handled() : FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnKeyUp(const FGeometry& WidgetGeometry, const FKeyEvent& KeyEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	// don't consume console key event as this will block the debug console from opening
	if (!IO.WantTextInput && KeyEvent.GetKey() == EKeys::Tilde)
	{
		return FReply::Unhandled();
	}

	AddKeyEvent(IO, KeyEvent, false);
	return IO.WantCaptureKeyboard ? FReply::Handled() : FReply::Unhandled();
}

void SImGuiWidgetBase::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	if (!HasMouseCapture())
	{
		FImGuiTickScope TickScope{ m_TickContext.Get() };

		for (int32 MouseButton = 0; MouseButton < ImGuiMouseButton_COUNT; ++MouseButton)
		{
			if (ImGui::IsMouseDown(MouseButton))
			{
				IO.AddMouseButtonEvent(MouseButton, /*down=*/false);
			}
		}
	}
	IO.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

FReply SImGuiWidgetBase::OnMouseButtonDown(const FGeometry& WidgetGeometry, const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	// TODO: When returning Unhandled we don't receive OnMouseButtonUp event so ImGui never clears the down state for the button
	// checking IO.WantCaptureMouse before adding mouse event seems to work well but feels wrong, are there any downsides to this setup :?

	if (IO.WantCaptureMouse)
	{
		IO.AddMouseButtonEvent(ImGuiUtils::UnrealToImGuiMouseButton(MouseEvent.GetEffectingButton()), /*down=*/true);

		FSlateThrottleManager::Get().DisableThrottle(true);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnMouseButtonUp(const FGeometry& WidgetGeometry, const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddMouseButtonEvent(ImGuiUtils::UnrealToImGuiMouseButton(MouseEvent.GetEffectingButton()), /*down=*/false);

	if (HasMouseCapture())
	{
		FSlateThrottleManager::Get().DisableThrottle(false);
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnMouseButtonDoubleClick(const FGeometry& WidgetGeometry, const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddMouseButtonEvent(ImGuiUtils::UnrealToImGuiMouseButton(MouseEvent.GetEffectingButton()), /*down=*/true);

	return FReply::Handled();
}

FReply SImGuiWidgetBase::OnMouseWheel(const FGeometry& WidgetGeometry, const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	if (!IO.WantCaptureMouse)
	{
		return FReply::Unhandled();
	}

	// initial zoom support
	if (IO.KeyCtrl)
	{
		m_WindowScale += MouseEvent.GetWheelDelta() * 0.1f;
		m_WindowScale = FMath::Clamp(m_WindowScale, 1.f, 4.f);
		m_ImGuiContext->Style.FontScaleMain = m_WindowScale;
	}
	else
	{
		IO.AddMouseWheelEvent(0.f, MouseEvent.GetWheelDelta());
	}

	return FReply::Handled();
}

FReply SImGuiWidgetBase::OnMouseMove(const FGeometry& WidgetGeometry, const FPointerEvent& MouseEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	FVector2f MousePosition = MouseEvent.GetScreenSpacePosition();
	if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) == 0)
	{
		MousePosition = WidgetGeometry.AbsoluteToLocal(MousePosition);
	}
	IO.AddMousePosEvent(MousePosition.X, MousePosition.Y);

	return FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& AnalogInputEvent)
{
	ImGuiIO& IO = m_ImGuiContext->IO;

	float Value = AnalogInputEvent.GetAnalogValue();
	IO.AddKeyAnalogEvent(ImGuiUtils::UnrealToImGuiKey(AnalogInputEvent.GetKey().GetFName()), FMath::Abs(Value) > 0.1f, Value);

	return IO.WantCaptureKeyboard ? FReply::Handled() : FReply::Unhandled();
}

FCursorReply SImGuiWidgetBase::OnCursorQuery(const FGeometry& WidgetGeometry, const FPointerEvent& CursorEvent) const
{
	ImGuiIO& IO = m_ImGuiContext->IO;
	if (!IO.WantCaptureMouse)
	{
		return FCursorReply::Cursor(EMouseCursor::Default);
	}

	return (m_CachedImGuiCursor == ImGuiMouseCursor_None) ? FCursorReply::Cursor(EMouseCursor::None) : FCursorReply::Cursor(ImGuiUtils::ImGuiToUnrealCursor(m_CachedImGuiCursor));
}

static bool AllowDragDropOperation(const FDragDropOperation* Operation)
{
	static const FString DockingDragOperationTypeId = TEXT("FDockingDragOperation");

	if (!Operation)
	{
		return false;
	}

	return !Operation->IsOfTypeImpl(DockingDragOperationTypeId);
}

void SImGuiWidgetBase::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	m_IsDragOverActive = false;

	ImGuiIO& IO = m_ImGuiContext->IO;
	IO.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

FReply SImGuiWidgetBase::OnDragOver(const FGeometry& WidgetGeometry, const FDragDropEvent& DragDropEvent)
{
	m_IsDragOverActive = true;

	ImGuiIO& IO = m_ImGuiContext->IO;
	FVector2f MousePosition = DragDropEvent.GetScreenSpacePosition();
	if ((IO.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) == 0)
	{
		MousePosition = WidgetGeometry.AbsoluteToLocal(MousePosition);
	}
	IO.AddMousePosEvent(MousePosition.X, MousePosition.Y);

	// NOTE: this is incorrect but needed to receive the OnDrop event :(
	return AllowDragDropOperation(DragDropEvent.GetOperation().Get()) ? FReply::Handled() : FReply::Unhandled();
}

FReply SImGuiWidgetBase::OnDrop(const FGeometry& WidgetGeometry, const FDragDropEvent& DragDropEvent)
{
	m_IsDragOverActive = false;
	LastDragDropOperation = DragDropEvent.GetOperation();

	// NOTE: this is incorrect but better than having drag drop events pass through to the viewpport.
	// probably only an issue when the widget is placed directly on the viewport (have to fix input events for that at some point...)
	return AllowDragDropOperation(DragDropEvent.GetOperation().Get()) ? FReply::Handled() : FReply::Unhandled();
}
#pragma endregion SLATE_INPUT

void SImGuiWidget::Construct(const FArguments& InArgs)
{
	Super::Construct(
		Super::FArguments()
		.MainViewportWindow(InArgs._MainViewportWindow)
		.ConfigFileName(InArgs._ConfigFileName)
		.bEnableViewports(InArgs._bEnableViewports));

	m_OnTickDelegate = InArgs._OnTickDelegate;
	m_OnClosedDelegate = InArgs._OnClosedDelegate;
	m_bSkipWindowCreation = InArgs._bTickDelegateCreatesWindow;
}

SImGuiWidget::~SImGuiWidget()
{
	m_OnClosedDelegate.ExecuteIfBound();
}

void SImGuiWidget::TickImGuiInternal(FImGuiTickContext* TickContext)
{
	FImGuiTickScope TickScope{ TickContext };

	if (m_bSkipWindowCreation)
	{
		m_OnTickDelegate.ExecuteIfBound(TickContext);
	}
	else
	{
		ImGuiDockNodeFlags DockingFlags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoTabBar | ImGuiDockNodeFlags_NoUndocking;
		const ImGuiID MainDockSpaceID = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), DockingFlags);

		ImGui::SetNextWindowDockID(MainDockSpaceID, ImGuiCond_Appearing);
		if (ImGui::Begin("SImGuiWidget_WidgetWindow", nullptr, ImGuiWindowFlags_NoDecoration))
		{
			m_OnTickDelegate.ExecuteIfBound(TickContext);
		}
		ImGui::End();
	}
}
