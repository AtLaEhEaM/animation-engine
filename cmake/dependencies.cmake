# Every third-party library, pinned by commit and SHA-256. Nothing has to be installed first.
include(FetchContent)

function(ae_declare name url sha256)
  FetchContent_Declare(${name} URL ${url} URL_HASH SHA256=${sha256} EXCLUDE_FROM_ALL SYSTEM ${ARGN})
endfunction()

ae_declare(asmjit https://github.com/asmjit/asmjit/archive/c5e044a02494a0f01c2399940b7cd50e59880d67.tar.gz
  8d170bc40b5c8808ef3ebfa404e15b15f94c454f1ee4f25e4c8d9e2d9ac0fea2
  SOURCE_SUBDIR unused) # Blend2D adds it to the build itself, through ASMJIT_DIR.
ae_declare(blend2d https://github.com/blend2d/blend2d/archive/58ca9460b4138af6e793184682e9324e0a8053b2.tar.gz
  b7887f581dc1340ce4c7198a4ccc96c79fd832fe099367db065c3b9ff5dfffd8)
ae_declare(sdl3 https://github.com/libsdl-org/SDL/archive/4efb4a0d95e8187a77f2574d197e6843e483c5bf.tar.gz # 3.4.22
  712c9ca459f1becf42fd141c5544f0ddb88050187430716049ea0c5d2cfb375e)
ae_declare(nlohmann_json https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
ae_declare(cli11 https://github.com/CLIUtils/CLI11/archive/cbd58a3696887b34c70949aef21a71735a0c2ad5.tar.gz # 2.7.2
  729e78cdd45a84aacd665c07566749487e2a9b86116cf059b8d513444d4ea1be)
ae_declare(xxhash https://github.com/Cyan4973/xxHash/archive/c87183a77d67f7d37e3d2d1b7eaac5e7c695e4f0.tar.gz # 0.8.4
  ed9fa05b338a5b308eca0c25e93fe4ba8e3adfaa6f94bedf1f39b0a0d1010751
  SOURCE_SUBDIR unused) # Header only.
ae_declare(miniaudio https://github.com/mackron/miniaudio/archive/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6.tar.gz # 0.11.26
  b142cefa199ec27cfe77c5da7514d4a82fdc208444dd0abef947efeada14b60d
  SOURCE_SUBDIR unused) # Only its decoders, and stb_vorbis.
ae_declare(catch2 https://github.com/catchorg/Catch2/archive/08092139210881f01a34e60c5f2fd6afa0ea4024.tar.gz # 3.16.1
  c66daf9f31712f673ebdffb074c90b5d7e61ea50adc6a1d2db95e798af027940)

FetchContent_MakeAvailable(asmjit)
set(ASMJIT_DIR "${asmjit_SOURCE_DIR}" CACHE PATH "" FORCE)
set(BLEND2D_STATIC ON CACHE BOOL "" FORCE)
set(BLEND2D_NO_INSTALL ON CACHE BOOL "" FORCE)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_UNIX_CONSOLE_BUILD ON CACHE BOOL "" FORCE) # Linux CI has no desktop packages.
set(SDL_GPU ON CACHE BOOL "" FORCE)
foreach(feature CAMERA JOYSTICK HAPTIC HIDAPI SENSOR POWER DIALOG TRAY)
  set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()

FetchContent_MakeAvailable(blend2d sdl3 nlohmann_json cli11 xxhash miniaudio catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
