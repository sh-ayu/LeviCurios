set_xmakever("3.0.0")

add_rules("mode.release", "mode.debug")
add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("target_type")
    set_default("client")
    set_showmenu(true)
    set_values("server", "client")
    set_description("Build target for LeviLamina (client or server/BDS)")
option_end()

local target_type = get_config("target_type") or "client"

add_requires("levilamina 26.60.10", {configs = {target_type = target_type}})
add_requires("levibuildscript 0.6.2")
add_requires("nlohmann_json v3.12.0")

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

target("LeviCurios")
    set_kind("shared")
    set_languages("c++20")
    set_toolchains("clang-cl")
    set_runtimes("MD")
    add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1", "LEVI_CURIOS_BUILDING_DLL=1")
    if target_type == "client" then
        add_defines("LL_PLAT_C", "LEVI_CURIOS_CLIENT=1")
        add_syslinks("user32")
    else
        add_defines("LL_PLAT_S", "LEVI_CURIOS_SERVER=1")
    end
    add_cxflags(
        "/utf-8",
        "/W4",
        "-Wno-microsoft-cast",
        "-Wno-invalid-offsetof",
        "-Wno-c++2b-extensions",
        "-Wno-microsoft-include",
        "-Wno-overloaded-virtual",
        "-Wno-ignored-qualifiers",
        "-Wno-missing-field-initializers",
        "-Wno-potentially-evaluated-expression",
        "-Wno-pragma-system-header-outside-header",
        "-Wno-unused-parameter"
    )
    add_includedirs("include", "src")
    add_files("src/core/*.cpp")
    add_files("src/api/*.cpp")
    add_files("src/net/*.cpp")
    add_files("src/game/*.cpp")
    add_files("src/mod/*.cpp")
    if target_type == "client" then
        add_files("src/client/*.cpp")
    end
    add_packages("levilamina", "nlohmann_json")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modName = "LeviCurios",
        modFile = "LeviCurios.dll",
        modVersion = "1.0.1",
        modPlatform = target_type
    })

    after_build(function (target)
        import("utils.archive")
        local tt = get_config("target_type") or "client"
        local outRoot = path.join(os.projectdir(), "bin", tt)
        local modDir = path.join(outRoot, "LeviCurios")
        if os.isdir(modDir) then
            os.rmdir(modDir)
        end
        os.mkdir(modDir)
        os.cp(target:targetfile(), path.join(modDir, "LeviCurios.dll"))

        local manifest = string.format([[{
  "name": "LeviCurios",
  "entry": "LeviCurios.dll",
  "version": "1.0.1",
  "type": "native",
  "platform": "%s",
  "description": "Universal accessory slots library (Curios/Trinkets-style) for LeviLamina client and server.",
  "author": "sh-ayu"
}
]], tt)
        io.writefile(path.join(modDir, "manifest.json"), manifest)

        local zipPath = path.join(outRoot, "LeviCurios-" .. tt .. "-windows-x64.zip")
        if os.isfile(zipPath) then
            os.rm(zipPath)
        end
        archive.archive(zipPath, {"LeviCurios"}, {curdir = outRoot})
    end)
target_end()

target("levicurios_tests")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    set_toolchains("clang-cl")
    set_runtimes("MD")
    add_undefines("NDEBUG")
    add_defines("NOMINMAX", "UNICODE")
    add_cxflags("/utf-8", "/W4", "-Wno-unused-parameter")
    add_includedirs("include", "src")
    add_files("src/core/*.cpp")
    add_files("tests/*.cpp")
    add_packages("nlohmann_json")
    add_tests("default")
target_end()
