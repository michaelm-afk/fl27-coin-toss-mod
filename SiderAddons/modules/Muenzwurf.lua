-- Muenzwurf.lua - Lademodul der FL27-Muenzwurf-Mod.
-- Laedt content\muenzwurf\fl27_muenzwurf.dll einmal beim Start und meldet ihr die Team-IDs jeder Partie
-- (Sider-Ereignis set_teams) sowie die Farben der fuer die Partie gewaehlten Trikots (Sider-Ereignis set_kits, einmal je Partie).
-- Alles Weitere macht die DLL. Braucht luajit.ext.enabled = 1.
-- Kein Code pro Bild, kein pcall: jede Stufe prueft ihr Ergebnis selbst.
local m = {}
local dll, mw_teams, mw_farben

local function laden(ctx)
    ffi.cdef([[
        void* Muenzwurf_LoadLibraryW(const uint16_t*) __asm__("LoadLibraryW");
        int Muenzwurf_MultiByteToWideChar(unsigned int, unsigned long, const char*, int, uint16_t*, int) __asm__("MultiByteToWideChar");
        void* Muenzwurf_GetProcAddress(void*, const char*) __asm__("GetProcAddress");
        typedef int (*muenzwurf_start_t)(void);
        typedef int (*muenzwurf_teams_t)(unsigned int, unsigned int);
        typedef int (*muenzwurf_farben_t)(int, int, int, int, int, int, int, int);
    ]])
    local pfad = ctx.sider_dir .. "content\\muenzwurf\\fl27_muenzwurf.dll"
    local n = ffi.C.Muenzwurf_MultiByteToWideChar(65001, 0, pfad, -1, nil, 0)
    if n <= 0 then log("Muenzwurf: Pfad nicht umwandelbar") return end
    local w = ffi.new("uint16_t[?]", n)
    ffi.C.Muenzwurf_MultiByteToWideChar(65001, 0, pfad, -1, w, n)
    dll = ffi.C.Muenzwurf_LoadLibraryW(w)
    if dll == nil then log("Muenzwurf: DLL nicht geladen: " .. pfad) return end
    local s = ffi.C.Muenzwurf_GetProcAddress(dll, "mw_start")
    local t = ffi.C.Muenzwurf_GetProcAddress(dll, "mw_teams")
    if s == nil or t == nil then log("Muenzwurf: Einsprungpunkte fehlen") dll = nil return end
    mw_teams = ffi.cast("muenzwurf_teams_t", t)
    local f = ffi.C.Muenzwurf_GetProcAddress(dll, "mw_farben")
    if f ~= nil then mw_farben = ffi.cast("muenzwurf_farben_t", f) end
    log("Muenzwurf: DLL geladen, Start=" .. tostring(ffi.cast("muenzwurf_start_t", s)()))
end

function m.set_teams(ctx, home, away)
    if mw_teams ~= nil and home ~= nil and away ~= nil then mw_teams(home, away) end
end

-- "#RRGGBB" -> Zahl, sonst -1 (Farbe fehlt)
local function farbe(s)
    if type(s) ~= "string" or #s ~= 7 or s:sub(1, 1) ~= "#" then return -1 end
    local n = tonumber(s:sub(2), 16)
    if n == nil then return -1 end
    return n
end

local function kitfarben(info)
    if type(info) ~= "table" then return -1, -1, -1, -1 end
    local trikot = farbe(info.ShirtColor1)
    if trikot < 0 then trikot = farbe(info.UniColor_Color1) end
    local hose = farbe(info.ShortsColor)
    local stutzen = farbe(info.SocksColor)
    local kit = -1
    -- Trikot aus dem Dateinamen: u<Team>p<N> = Feldspieler-Trikot N (1 Heim, 2 Auswaerts, ...)
    if type(info.KitFile) == "string" then
        local n = string.match(info.KitFile, "p(%d+)$")
        if n ~= nil then kit = tonumber(n) end
    end
    return trikot, hose, stutzen, kit
end

-- Diagnose (einmal je Partie): alle Felder der Trikot-Info, sortiert
local function felder(info)
    if type(info) ~= "table" then return tostring(info) end
    local teile = {}
    for k, v in pairs(info) do teile[#teile + 1] = tostring(k) .. "=" .. tostring(v) end
    table.sort(teile)
    return table.concat(teile, ", ")
end

function m.set_kits(ctx, home_info, away_info)
    log("Muenzwurf: set_kits Heim {" .. felder(home_info) .. "}")
    log("Muenzwurf: set_kits Gast {" .. felder(away_info) .. "}")
    local ht, hh, hs, hk = kitfarben(home_info)
    local gt, gh, gs, gk = kitfarben(away_info)
    log(string.format("Muenzwurf: Trikots Heim kit %d %06X/%06X/%06X, Gast kit %d %06X/%06X/%06X", hk, ht % 16777216, hh % 16777216, hs % 16777216, gk, gt % 16777216, gh % 16777216, gs % 16777216))
    if mw_farben ~= nil then mw_farben(ht, hh, hs, gt, gh, gs, hk, gk) end
end

function m.init(ctx)
    if ffi == nil then log("Muenzwurf: luajit.ext.enabled = 1 fehlt in sider.ini") return end
    laden(ctx)
    ctx.register("set_teams", m.set_teams)
    ctx.register("set_kits", m.set_kits)
end

return m
