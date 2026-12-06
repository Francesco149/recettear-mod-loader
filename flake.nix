{
  description = "Recettear Mod Loader — a stability-first native mod loader (d3d8.dll proxy + LuaJIT) for retail Recettear.";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
    # the launcher's toolchain: a rustc with the x86_64-pc-windows-gnu target (stock nixpkgs rustc has none)
    rust-overlay.url = "github:oxalica/rust-overlay";
    rust-overlay.inputs.nixpkgs.follows = "nixpkgs";
  };

  outputs = { self, nixpkgs, flake-utils, rust-overlay }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = import nixpkgs { inherit system; overlays = [ rust-overlay.overlays.default ]; };
        # Launcher (S12): Rust + egui, cross-built to one 64-bit Windows exe; mingw-w64 gcc links it, and rust's
        # windows-gnu std wants winpthreads (a separate output).  Its own shell: the default one stays as it was.
        rustToolchain = pkgs.rust-bin.stable.latest.default.override { targets = [ "x86_64-pc-windows-gnu" "x86_64-unknown-linux-gnu" ]; };
        mingwW64 = pkgs.pkgsCross.mingwW64.buildPackages;
        mingwPthreads = pkgs.pkgsCross.mingwW64.windows.pthreads;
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
        # nix develop .#launcher --command cargo test --manifest-path launcher/Cargo.toml
        # nix develop .#launcher --command cargo build --manifest-path launcher/Cargo.toml -p rml-gui --release --target x86_64-pc-windows-gnu
        # Linux (portable: glibc 2.28, plain /lib64 interpreter — SteamOS and older distros):
        # nix develop .#launcher --command cargo zigbuild --manifest-path launcher/Cargo.toml -p rml-gui --release --target x86_64-unknown-linux-gnu.2.28
        devShells.launcher = pkgs.mkShell {
          name = "recettear-launcher-dev";
          packages = [ rustToolchain mingwW64.gcc pkgs.git pkgs.cargo-zigbuild pkgs.zig ];
          shellHook = ''
            export CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=x86_64-w64-mingw32-gcc
            export CARGO_TARGET_X86_64_PC_WINDOWS_GNU_RUSTFLAGS="-L native=${mingwPthreads}/lib"
          '';
        };
      });
}
