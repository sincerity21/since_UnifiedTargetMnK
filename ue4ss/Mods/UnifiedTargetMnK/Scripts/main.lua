--[[
  UnifiedTargetMnK (by sincerity2103) — Thin UE4SS v3 Lua shim for UnifiedTargetMnK.dll.

  Responsibilities:
    1. Load and initialize `UnifiedTargetMnK.dll` via ABI-neutral `luaopen_UnifiedTargetMnK`
       (zero Lua C ABI coupling).
    2. Queue a single game-thread sync in case UE4SS mods were hot-reloaded after AC7 already
       loaded keybindings (on normal boot, the BindKeys hook catches save load automatically).
    3. Register UE4SS console commands:
         unifiedtarget_reload — reload UnifiedTargetMnK.ini and rebuild M&K bindings live
         unifiedtarget_status — print active hook & mirrored key status to UnifiedTargetMnK.log
]]

local TAG = "[UnifiedTargetMnK] "

local function log(msg)
    print(TAG .. tostring(msg) .. "\n")
end

local function resolve_mod_dir()
    local src = debug and debug.getinfo and debug.getinfo(1, "S").source
    if type(src) ~= "string" then
        return nil
    end
    src = src:gsub("^@", ""):gsub("\\", "/")
    local scripts_dir = src:match("^(.*)/[^/]+$")
    if not scripts_dir then
        return nil
    end
    return scripts_dir:match("^(.*)/[^/]+$")
end

local mod_dir = resolve_mod_dir()
if not mod_dir then
    log("ERROR: Unable to resolve mod directory.")
    return
end

local dll_path = (mod_dir .. "/UnifiedTargetMnK.dll"):gsub("/", "\\")

local init_fn, init_err = package.loadlib(dll_path, "luaopen_UnifiedTargetMnK")
if not init_fn then
    log("ERROR: Failed loading UnifiedTargetMnK.dll: " .. tostring(init_err))
    return
end

local ok_init, run_err = pcall(init_fn)
if not ok_init then
    log("ERROR: luaopen_UnifiedTargetMnK failed: " .. tostring(run_err))
    return
end

log("Initialized UnifiedTargetMnK v1.1.1 by sincerity2103 — see UnifiedTargetMnK.log for status and mirrored keys.")

local sync_fn   = package.loadlib(dll_path, "lua_UnifiedTargetMnK_Sync")
local reload_fn = package.loadlib(dll_path, "lua_UnifiedTargetMnK_Reload")
local status_fn = package.loadlib(dll_path, "lua_UnifiedTargetMnK_Status")

if type(ExecuteInGameThread) == "function" and type(sync_fn) == "function" then
    ExecuteInGameThread(function()
        pcall(sync_fn)
    end)
end

if type(RegisterConsoleCommandHandler) == "function" then
    if type(reload_fn) == "function" then
        pcall(RegisterConsoleCommandHandler, "unifiedtarget_reload", function()
            ExecuteInGameThread(function()
                local ok, err = pcall(reload_fn)
                if ok then
                    log("Reloaded UnifiedTargetMnK.ini and rebuilt M&K keybinds — see UnifiedTargetMnK.log.")
                else
                    log("ERROR: unifiedtarget_reload failed: " .. tostring(err))
                end
            end)
            return true
        end)
    end

    if type(status_fn) == "function" then
        pcall(RegisterConsoleCommandHandler, "unifiedtarget_status", function()
            ExecuteInGameThread(function()
                pcall(status_fn)
                log("Wrote current status to UnifiedTargetMnK.log.")
            end)
            return true
        end)
    end
end
