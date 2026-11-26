{
  description = "Recettear Mod Loader — a stability-first native mod loader (d3d8.dll proxy + LuaJIT) for retail Recettear.";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = import nixpkgs { inherit system; };
        # The game is a 32-bit Win32 PE: the proxy d3d8.dll and every native mod target i686.
        mingw32 = pkgs.pkgsCross.mingw32.buildPackages;
        # LuaJIT source, cross-built to a 32-bit Windows static lib by core/Makefile.  Its buildvm runs on
        # the host and must match the target pointer size, hence a 32-bit host gcc.  JIT compiled out.
        luajitSrc = pkgs.luajit.src;
        hostCC32 = "${pkgs.pkgsi686Linux.buildPackages.gcc}/bin/gcc";
        # Dear ImGui sources (S3: the DX9 dev overlay).
        imguiSrc = pkgs.imgui.src;
      in {
        devShells.default = pkgs.mkShell {
          name = "recettear-mod-loader-dev";
          packages = with pkgs; [ mingw32.gcc mingw32.binutils gnumake python3 git jq ripgrep file binutils ];
          shellHook = ''
            export RML_ROOT=$PWD
            export LUAJIT_SRC="${luajitSrc}"
            export LUAJIT_HOST_CC="${hostCC32}"
            export IMGUI_DIR="${imguiSrc}"
          '';
        };
      });
}
