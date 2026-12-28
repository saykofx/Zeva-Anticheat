#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include <windowsx.h>
#include <cmath>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

LATE_MODULE(SoftKillFov);

namespace SoftKillFov
{
    using namespace Gdiplus;

    static const Color kBlue(255, 47, 128, 246);
    static const Color kBlueHot(255, 59, 148, 255);
    static const Color kBg(255, 28, 28, 30);
    static const Color kTrack(255, 55, 55, 58);
    static const Color kText(255, 245, 245, 247);
    static const Color kMuted(255, 170, 170, 175);

    constexpr float kDefaultFov = 80.f;
    constexpr float kMinFov = 60.f;
    constexpr float kMaxFov = 120.f;
    constexpr int kPanelW = 420;
    constexpr int kPanelH = 140;
    constexpr int kPad = 10;

    static HWND gHwnd = nullptr;
    static HWND gGameHwnd = nullptr;
    static volatile LONG gUserOpen = 0;
    static volatile LONG gRunning = 0;
    static float gFov = 90.f;
    static bool gFovEnabled = true;
    static bool gFovDirty = false;
    static bool gEditOnRelease = false;
    static bool gDraggingSlider = false;
    static bool gDraggingWin = false;
    static POINT gDragMouse {};
    static POINT gDragOrigin {};
    static int gHover = 0;
    static ULONG_PTR gGdipToken = 0;
    static bool gNeedsRedraw = true;
    static ULONGLONG gInsertCooldownUntil = 0;
    static bool gInsertArmed = true;
    static char gClosedForTicket[512] {};
    static bool gFovOffsetLogged = false;
    static ULONGLONG gLastFovApplyMs = 0;
    static int gFovOffDefault = 0;
    static int gFovOffLocked = 0;
    static int gFovOffAngle = 0;

    static float L() { return (float)kPad; }
    static float T() { return (float)kPad; }
    static float R() { return (float)(kPanelW - kPad); }
    static float B() { return (float)(kPanelH - kPad); }

    static RectF RcClose() { return { R() - 26.f, T() + 10.f, 18.f, 18.f }; }
    static RectF RcFovBox() { return { L() + 16.f, T() + 48.f, 18.f, 18.f }; }
    static RectF RcSlider() { return { L() + 150.f, T() + 50.f, 200.f, 14.f }; }
    static RectF RcEorBox() { return { L() + 16.f, T() + 88.f, 18.f, 18.f }; }

    static bool PtInF(const RectF& r, float x, float y)
    {
        return x >= r.X && x < r.X + r.Width && y >= r.Y && y < r.Y + r.Height;
    }

    static float ThumbX()
    {
        const RectF t = RcSlider();
        const float t01 = (gFov - kMinFov) / (kMaxFov - kMinFov);
        return t.X + t01 * t.Width;
    }

    static void SetFovFromX(float x)
    {
        const RectF t = RcSlider();
        float t01 = (x - t.X) / t.Width;
        if (t01 < 0.f)
            t01 = 0.f;
        if (t01 > 1.f)
            t01 = 1.f;
        gFov = kMinFov + t01 * (kMaxFov - kMinFov);
        gFov = (float)(int)(gFov + 0.5f);
        if (gFovEnabled)
            gFovDirty = true;
        gNeedsRedraw = true;
    }

    static BOOL CALLBACK EnumGameWnd(HWND hwnd, LPARAM lp)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd))
            return TRUE;
        wchar_t cls[128] {};
        GetClassNameW(hwnd, cls, 128);
        if (wcsstr(cls, L"UnrealWindow") || wcsstr(cls, L"Fortnite"))
        {
            *(HWND*)lp = hwnd;
            return FALSE;
        }
        RECT r {};
        GetClientRect(hwnd, &r);
        if ((r.right - r.left) > 400 && (r.bottom - r.top) > 300)
        {
            HWND* out = (HWND*)lp;
            if (!*out)
                *out = hwnd;
        }
        return TRUE;
    }

    static HWND FindGameWindow()
    {
        HWND found = nullptr;
        EnumWindows(EnumGameWnd, (LPARAM)&found);
        return found;
    }

    static bool IsOurProcessForeground()
    {
        HWND fg = GetForegroundWindow();
        if (!fg)
            return false;
        if (fg == gHwnd)
            return true;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId())
            return true;
        HWND root = GetAncestor(fg, GA_ROOT);
        if (root && root != fg)
        {
            GetWindowThreadProcessId(root, &pid);
            if (pid == GetCurrentProcessId())
                return true;
        }
        return false;
    }

    static UObject* GetLocalPlayerController()
    {
        auto* world = UWorld::GetWorld();
        if (!world || IsBadReadPtr(world, sizeof(void*)))
            return nullptr;
        auto* gi = world->OwningGameInstance;
        if (!gi || IsBadReadPtr(gi, sizeof(void*)))
            return nullptr;
        if (gi->LocalPlayers.Num() <= 0)
            return nullptr;
        auto* lp = gi->LocalPlayers[0];
        if (!lp || IsBadReadPtr(lp, sizeof(void*)))
            return nullptr;
        auto* pc = lp->PlayerController;
        if (!pc || IsBadReadPtr(pc, sizeof(void*)))
            return nullptr;
        return pc;
    }

    static UObject* GetPlayerCameraManager(UObject* pc)
    {
        if (!pc)
            return nullptr;
        static int off = -1;
        if (off < 0)
        {
            off = (int)pc->GetOffset(_("PlayerCameraManager"));
            if (off <= 0)
                off = (int)pc->GetOffset("PlayerCameraManager");
        }
        if (off <= 0)
            return nullptr;
        auto* pcm = *(UObject**)(uintptr_t(pc) + off);
        if (!pcm || IsBadReadPtr(pcm, sizeof(void*)))
            return nullptr;
        return pcm;
    }

    static int ResolveFovOffset(UObject* pcm, const char* plain, const char* obf = nullptr)
    {
        if (!pcm)
            return 0;
        int off = (int)pcm->GetOffset(plain);
        if (off <= 0 && obf)
            off = (int)pcm->GetOffset(obf);
        return off;
    }

    static bool WriteFovOffset(UObject* pcm, int off, float value)
    {
        if (!pcm)
            return false;
        if (off <= 0)
            return false;
        auto* p = (float*)(uintptr_t(pcm) + off);
        if (IsBadWritePtr(p, sizeof(float)))
            return false;
        *p = value;
        return true;
    }

    static void ApplyFovOnce(bool force)
    {
        const bool inMatch = SoftKill_IsInMatch();
        if (!force && !gFovDirty && !(gFovEnabled && inMatch))
            return;
        if (gFovEnabled && inMatch && !gFovDirty && !force)
        {
            const ULONGLONG now = GetTickCount64();
            if (now - gLastFovApplyMs < 50)
                return;
            gLastFovApplyMs = now;
        }

        auto* pcm = GetPlayerCameraManager(GetLocalPlayerController());
        if (!pcm)
            return;

        if (gFovOffDefault <= 0)
            gFovOffDefault = ResolveFovOffset(pcm, "DefaultFOV", _("DefaultFOV"));
        if (gFovOffLocked <= 0)
            gFovOffLocked = ResolveFovOffset(pcm, "LockedFOV", _("LockedFOV"));
        if (gFovOffAngle <= 0)
            gFovOffAngle = ResolveFovOffset(pcm, "FOVAngle", _("FOVAngle"));

        const bool hasAnyOffset = (gFovOffDefault > 0) || (gFovOffLocked > 0) || (gFovOffAngle > 0);
        if (!hasAnyOffset)
            return;

        const float v = gFovEnabled ? gFov : kDefaultFov;
        bool wrote = false;
        wrote |= WriteFovOffset(pcm, gFovOffDefault, v);
        wrote |= WriteFovOffset(pcm, gFovOffLocked, v);
        wrote |= WriteFovOffset(pcm, gFovOffAngle, v);
        if (!wrote)
            return;

        if (!gFovOffsetLogged)
        {
            gFovOffsetLogged = true;
            char tag[120] {};
            sprintf_s(tag, "zeva_fov_off d=%d l=%d a=%d v=%.0f",
                gFovOffDefault, gFovOffLocked, gFovOffAngle, v);
            ZevaBootLog(tag);
        }
        gFovDirty = false;
    }

    static void RoundRectPath(GraphicsPath& path, float x, float y, float w, float h, float rad)
    {
        path.AddArc(x, y, rad, rad, 180, 90);
        path.AddArc(x + w - rad, y, rad, rad, 270, 90);
        path.AddArc(x + w - rad, y + h - rad, rad, rad, 0, 90);
        path.AddArc(x, y + h - rad, rad, rad, 90, 90);
        path.CloseFigure();
    }

    static void DrawCheckbox(Graphics& g, const RectF& box, bool on, bool hover)
    {
        const float rad = 4.f;
        GraphicsPath path;
        RoundRectPath(path, box.X, box.Y, box.Width, box.Height, rad);
        if (on)
        {
            SolidBrush fill(kBlue);
            g.FillPath(&fill, &path);
            Pen ck(Color(255, 255, 255, 255), 2.2f);
            ck.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            const float x = box.X;
            const float y = box.Y;
            g.DrawLine(&ck, x + 4.f, y + 9.f, x + 7.5f, y + 13.f);
            g.DrawLine(&ck, x + 7.5f, y + 13.f, x + 14.f, y + 5.f);
        }
        else
        {
            SolidBrush fill(hover ? Color(255, 48, 48, 52) : Color(255, 40, 40, 44));
            g.FillPath(&fill, &path);
            Pen border(Color(255, 80, 80, 88), 1.2f);
            g.DrawPath(&border, &path);
        }
    }

    static void DrawPanelTo(Graphics& g)
    {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.SetCompositingQuality(CompositingQualityHighQuality);
        g.Clear(Color(0, 0, 0, 0));

        const float x = L();
        const float y = T();
        const float w = R() - L();
        const float h = B() - T();
        const float rad = 10.f;

        for (int i = 3; i >= 1; --i)
        {
            GraphicsPath sh;
            RoundRectPath(sh, x - (float)i, y + (float)i * 0.5f, w + (float)i * 2, h + (float)i, rad + 2);
            SolidBrush sb(Color((BYTE)(22 / i), 0, 0, 0));
            g.FillPath(&sb, &sh);
        }

        GraphicsPath card;
        RoundRectPath(card, x, y, w, h, rad);
        SolidBrush bg(kBg);
        g.FillPath(&bg, &card);
        Pen edge(Color(180, 50, 50, 55), 1.f);
        g.DrawPath(&edge, &card);

        FontFamily ff(L"Segoe UI");
        Font title(&ff, 14.f, FontStyleBold, UnitPixel);
        Font body(&ff, 12.5f, FontStyleRegular, UnitPixel);
        Font value(&ff, 12.5f, FontStyleRegular, UnitPixel);

        SolidBrush white(kText);
        SolidBrush muted(kMuted);

        {
            StringFormat ctr;
            ctr.SetAlignment(StringAlignmentCenter);
            ctr.SetLineAlignment(StringAlignmentCenter);
            RectF titleBox { x, y + 8.f, w, 28.f };
            g.DrawString(L"Zeva", -1, &title, titleBox, &ctr, &white);
        }

        {
            RectF c = RcClose();
            if (gHover == 5)
            {
                SolidBrush hb(Color(160, 50, 50, 55));
                g.FillEllipse(&hb, c.X - 2.f, c.Y - 2.f, c.Width + 4.f, c.Height + 4.f);
            }
            Pen xp(kMuted, 1.8f);
            g.DrawLine(&xp, c.X + 3.f, c.Y + 3.f, c.X + c.Width - 3.f, c.Y + c.Height - 3.f);
            g.DrawLine(&xp, c.X + c.Width - 3.f, c.Y + 3.f, c.X + 3.f, c.Y + c.Height - 3.f);
        }

        DrawCheckbox(g, RcFovBox(), gFovEnabled, gHover == 1);
        g.DrawString(L"Field of View", -1, &body, PointF(L() + 42.f, T() + 48.f), &white);

        {
            RectF track = RcSlider();
            GraphicsPath rail;
            RoundRectPath(rail, track.X, track.Y + 3.f, track.Width, 8.f, 4.f);
            SolidBrush railBr(kTrack);
            g.FillPath(&railBr, &rail);

            const float tx = ThumbX();
            const float th = 16.f;
            const float tw = 10.f;
            GraphicsPath thumb;
            RoundRectPath(thumb, tx - tw * 0.5f, track.Y - 1.f, tw, th, 4.f);
            SolidBrush thumbBr(gHover == 2 || gDraggingSlider ? kBlueHot : kBlue);
            g.FillPath(&thumbBr, &thumb);

            wchar_t fovTxt[16] {};
            swprintf_s(fovTxt, L"%.0f", gFov);
            g.DrawString(fovTxt, -1, &value, PointF(track.X + track.Width + 12.f, track.Y - 1.f), &white);
        }

        DrawCheckbox(g, RcEorBox(), gEditOnRelease, gHover == 3);
        g.DrawString(L"Edit on Release", -1, &body, PointF(L() + 42.f, T() + 88.f), &white);
    }

    static void Present()
    {
        if (!gHwnd)
            return;

        BITMAPINFO bmi {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = kPanelW;
        bmi.bmiHeader.biHeight = -kPanelH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(mem, dib);

        {
            Graphics g(mem);
            DrawPanelTo(g);
        }

        auto* px = (BYTE*)bits;
        const int n = kPanelW * kPanelH;
        for (int i = 0; i < n; ++i)
        {
            BYTE* p = px + i * 4;
            const BYTE a = p[3];
            p[0] = (BYTE)((p[0] * a) / 255);
            p[1] = (BYTE)((p[1] * a) / 255);
            p[2] = (BYTE)((p[2] * a) / 255);
        }

        POINT ptSrc { 0, 0 };
        SIZE size { kPanelW, kPanelH };
        POINT ptDst {};
        RECT wr {};
        GetWindowRect(gHwnd, &wr);
        ptDst.x = wr.left;
        ptDst.y = wr.top;

        BLENDFUNCTION bf { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(gHwnd, screen, &ptDst, &size, mem, &ptSrc, 0, &bf, ULW_ALPHA);

        SelectObject(mem, old);
        DeleteObject(dib);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        gNeedsRedraw = false;
    }

    static int HitTest(float x, float y)
    {
        if (PtInF(RcClose(), x, y))
            return 5;
        RectF sliderHit = RcSlider();
        sliderHit.Y -= 6.f;
        sliderHit.Height += 12.f;
        sliderHit.Width += 36.f;
        if (PtInF(sliderHit, x, y))
            return 2;
        RectF fovRow { RcFovBox().X, RcFovBox().Y - 2.f, 130.f, 24.f };
        if (PtInF(fovRow, x, y))
            return 1;
        RectF eorRow { RcEorBox().X, RcEorBox().Y - 2.f, 160.f, 24.f };
        if (PtInF(eorRow, x, y))
            return 3;
        return 0;
    }

    static void HidePanelWindow()
    {
        if (!gHwnd)
            return;
        SetWindowPos(gHwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    }

    static void ShowPanelWindow()
    {
        if (!gHwnd)
            return;
        if (!gGameHwnd || !IsWindow(gGameHwnd))
            gGameHwnd = FindGameWindow();

        int x = 40, y = 90;
        if (gGameHwnd)
        {
            POINT tl { 40, 90 };
            ClientToScreen(gGameHwnd, &tl);
            x = tl.x;
            y = tl.y;
        }

        SetWindowPos(gHwnd, HWND_TOPMOST, x, y, kPanelW, kPanelH,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
        gNeedsRedraw = true;
        ZevaBootLog("zeva_panel_show");
    }

    static void CloseUser()
    {
        InterlockedExchange(&gUserOpen, 0);
        HidePanelWindow();
        ZevaBootLog("zeva_panel_close");
    }

    static void CloseForMatchmakingIfNeeded()
    {
        if (!gLastHttpMmPath[0])
            return;
        if (!strstr(gLastHttpMmPath, "matchmakingservice/ticket")
            && !strstr(gLastHttpMmPath, "MatchmakingService/ticket"))
            return;
        if (strcmp(gClosedForTicket, gLastHttpMmPath) == 0)
            return;
        strncpy_s(gClosedForTicket, gLastHttpMmPath, _TRUNCATE);
        if (InterlockedCompareExchange(&gUserOpen, 0, 0) != 0)
        {
            InterlockedExchange(&gUserOpen, 0);
            HidePanelWindow();
            ZevaBootLog("zeva_panel_close_mm");
        }
    }

    static void SyncVisibility()
    {
        CloseForMatchmakingIfNeeded();

        const bool want = InterlockedCompareExchange(&gUserOpen, 0, 0) != 0;
        const bool gameFg = IsOurProcessForeground();
        const bool shouldShow = want && gameFg;
        const bool visible = IsWindowVisible(gHwnd) != FALSE;

        if (shouldShow && !visible)
            ShowPanelWindow();
        else if (!shouldShow && visible)
            HidePanelWindow();
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_PAINT:
        {
            PAINTSTRUCT ps {};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            gNeedsRedraw = true;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
        {
            const float x = (float)GET_X_LPARAM(lParam);
            const float y = (float)GET_Y_LPARAM(lParam);
            if (gDraggingWin)
            {
                POINT cur {};
                GetCursorPos(&cur);
                SetWindowPos(hwnd, nullptr, gDragOrigin.x + (cur.x - gDragMouse.x),
                    gDragOrigin.y + (cur.y - gDragMouse.y), 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            else if (gDraggingSlider)
            {
                SetFovFromX(x);
                ApplyFovOnce(true);
            }
            else
            {
                const int h = HitTest(x, y);
                if (h != gHover)
                {
                    gHover = h;
                    gNeedsRedraw = true;
                }
            }
            TRACKMOUSEEVENT tme { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            gHover = 0;
            gNeedsRedraw = true;
            return 0;
        case WM_LBUTTONDOWN:
        {
            const float x = (float)GET_X_LPARAM(lParam);
            const float y = (float)GET_Y_LPARAM(lParam);
            const int h = HitTest(x, y);
            if (h == 5)
            {
                CloseUser();
                return 0;
            }
            if (h == 2)
            {
                gDraggingSlider = true;
                SetCapture(hwnd);
                SetFovFromX(x);
                ApplyFovOnce(true);
                return 0;
            }
            if (h == 1)
            {
                gFovEnabled = !gFovEnabled;
                gFovDirty = true;
                ApplyFovOnce(true);
                gNeedsRedraw = true;
                ZevaBootLog(gFovEnabled ? "zeva_fov_on" : "zeva_fov_off");
                return 0;
            }
            if (h == 3)
            {
                gEditOnRelease = !gEditOnRelease;
                SoftKill_SetEditOnRelease(gEditOnRelease);
                ZevaBootLog(gEditOnRelease ? "zeva_eor_on" : "zeva_eor_off");
                gNeedsRedraw = true;
                return 0;
            }
            if (y < T() + 40.f)
            {
                gDraggingWin = true;
                SetCapture(hwnd);
                GetCursorPos(&gDragMouse);
                RECT wr {};
                GetWindowRect(hwnd, &wr);
                gDragOrigin = { wr.left, wr.top };
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (gDraggingSlider || gDraggingWin)
            {
                gDraggingSlider = false;
                gDraggingWin = false;
                ReleaseCapture();
                ApplyFovOnce(true);
            }
            return 0;
        case WM_CLOSE:
            CloseUser();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    static void CreatePanel()
    {
        GdiplusStartupInput in;
        GdiplusStartup(&gGdipToken, &in, nullptr);

        WNDCLASSEXW wc {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"ZevaPanel";
        RegisterClassExW(&wc);

        gGameHwnd = FindGameWindow();

        gHwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"ZevaPanel",
            L"Zeva",
            WS_POPUP,
            40, 90, kPanelW, kPanelH,
            nullptr, nullptr, wc.hInstance, nullptr);

        ShowWindow(gHwnd, SW_HIDE);
        Present();
    }

    static DWORD WINAPI ThreadMain(LPVOID)
    {
        CreatePanel();
        ZevaBootLog("zeva_panel_ready");

        MSG msg {};
        while (InterlockedCompareExchange(&gRunning, 1, 1) == 1)
        {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            const bool rawInsert = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
            if (!rawInsert)
                gInsertArmed = true;

            const ULONGLONG now = GetTickCount64();
            if (gInsertArmed && rawInsert && now >= gInsertCooldownUntil)
            {
                gInsertArmed = false;
                gInsertCooldownUntil = now + 450;
                if (InterlockedCompareExchange(&gUserOpen, 1, 0) == 0)
                {
                    gEditOnRelease = SoftKill_GetEditOnRelease();
                    gNeedsRedraw = true;
                    ZevaBootLog("zeva_panel_open");
                }
                else
                {
                    CloseUser();
                }
            }

            SyncVisibility();
            if (IsWindowVisible(gHwnd) && gNeedsRedraw)
            {
                __try
                {
                    Present();
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    ZevaBootLog("zeva_panel_present_av");
                }
            }

            ApplyFovOnce(false);

            Sleep(16);
        }

        if (gGdipToken)
            GdiplusShutdown(gGdipToken);
        return 0;
    }
}

void SoftKillFov__LateInit()
{
    fuckIda;
    if (FortniteCL != 18675304)
        return;

    if (InterlockedCompareExchange(&SoftKillFov::gRunning, 1, 0) != 0)
        return;

    CreateThread(nullptr, 0, SoftKillFov::ThreadMain, nullptr, 0, nullptr);
    ZevaBootLog("zeva_panel_module");
    wipeFunction(SoftKillFov__LateInit);
}
