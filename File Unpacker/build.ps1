$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot.Replace('\','/')
$third = "$root/third-party"
New-Item -ItemType Directory -Path $third -Force | Out-Null
function Invoke-Checked([scriptblock]$command) { & $command; if ($LASTEXITCODE) { throw "Build command failed ($LASTEXITCODE)." } }
function Fetch-Source([string]$name,[string]$uri,[string]$sha256) {
    $archive = "$third/$name.tar.gz"
    if (!(Test-Path -LiteralPath $archive)) { Invoke-Checked { curl.exe --fail --location --silent --show-error $uri --output $archive } }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $sha256) { throw "Incorrect SHA-256 for $name" }
    if (!(Test-Path -LiteralPath "$third/$name" -PathType Container)) {
        if($name -eq 'zstd-1.5.7'){Invoke-Checked { tar -xf $archive --exclude 'zstd-1.5.7/tests/cli-tests/bin/unzstd' --exclude 'zstd-1.5.7/tests/cli-tests/bin/zstdcat' -C $third }}
        else{Invoke-Checked { tar -xf $archive -C $third }}
    }
}
Fetch-Source 'zlib-1.4' 'https://github.com/madler/zlib/archive/refs/tags/v1.4.tar.gz' '4331355048E286908260FDBEAA0B8CF75CEAF2907C75855A093A6487C7032AAA'
Fetch-Source 'libarchive-3.8.11' 'https://github.com/libarchive/libarchive/archive/refs/tags/v3.8.11.tar.gz' '6E9560B2E0659FF688C5EFB7717A68BB06B28EF65A69ADDCD6C424EAF9C319B1'
Fetch-Source 'bzip2-1.0.8' 'https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz' 'AB5A03176EE106D3F0FA90E381DA478DDAE405918153CCA248E682CD0C4A2269'
Fetch-Source 'xz-5.8.5' 'https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz' '7393BD41EBAC79C9817547F27B599A55DB5574978F5902453F5A9E6665FEC789'
Fetch-Source 'zstd-1.5.7' 'https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz' 'EB33E51F49A15E023950CD7825CA74A4A2B43DB8354825AC24FC1B7EE09E6FA3'
Invoke-Checked { cmake -S "$third/zlib-1.4" -B "$third/zlib-build" -A x64 -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded }
Invoke-Checked { cmake --build "$third/zlib-build" --config Release --parallel }
Invoke-Checked { cmake --install "$third/zlib-build" --config Release --prefix "$third/prefix" }
Invoke-Checked { cmake -S "$root/cmake/bzip2" -B "$third/bzip2-build" -A x64 "-DBZIP2_SOURCE_DIR=$third/bzip2-1.0.8" }
Invoke-Checked { cmake --build "$third/bzip2-build" --config Release --parallel }
Invoke-Checked { cmake --install "$third/bzip2-build" --config Release --prefix "$third/prefix" }
Invoke-Checked { cmake -S "$third/xz-5.8.5" -B "$third/xz-build" -A x64 -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF -DXZ_NLS=OFF -DXZ_DOC=OFF -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded }
Invoke-Checked { cmake --build "$third/xz-build" --config Release --parallel 8 }
Invoke-Checked { cmake --install "$third/xz-build" --config Release --prefix "$third/prefix" }
Invoke-Checked { cmake -S "$third/zstd-1.5.7/build/cmake" -B "$third/zstd-build" -A x64 -DZSTD_BUILD_SHARED=OFF -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_PROGRAMS=OFF -DZSTD_BUILD_TESTS=OFF -DZSTD_MULTITHREAD_SUPPORT=OFF -DZSTD_USE_STATIC_RUNTIME=ON -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded }
Invoke-Checked { cmake --build "$third/zstd-build" --config Release --parallel 8 }
Invoke-Checked { cmake --install "$third/zstd-build" --config Release --prefix "$third/prefix" }
Invoke-Checked { cmake -S "$third/libarchive-3.8.11" -B "$third/archive-build" -A x64 -DBUILD_SHARED_LIBS=OFF -DMSVC_USE_STATIC_CRT=ON -DENABLE_TEST=OFF -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_OPENSSL=OFF -DENABLE_LZ4=OFF -DENABLE_LZMA=ON -DENABLE_ZSTD=ON -DENABLE_BZip2=ON -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF -DENABLE_ICONV=OFF -DENABLE_LIBB2=OFF "-DZLIB_LIBRARY=$third/prefix/lib/libzs.lib" "-DZLIB_INCLUDE_DIR=$third/prefix/include" "-DBZIP2_INCLUDE_DIR=$third/prefix/include" "-DBZIP2_LIBRARY_RELEASE=$third/prefix/lib/bz2.lib" "-DLIBLZMA_INCLUDE_DIR=$third/prefix/include" "-DLIBLZMA_LIBRARY=$third/prefix/lib/lzma.lib" "-DZSTD_INCLUDE_DIR=$third/prefix/include" "-DZSTD_LIBRARY=$third/prefix/lib/zstd_static.lib" }
Invoke-Checked { cmake --build "$third/archive-build" --config Release --parallel 8 }
Invoke-Checked { cmake --install "$third/archive-build" --config Release --prefix "$third/prefix" }
Invoke-Checked { cmake -S $root -B "$root/build" -A x64 }
Invoke-Checked { cmake --build "$root/build" --config Release --parallel }
Invoke-Checked { ctest --test-dir "$root/build" -C Release --output-on-failure }
