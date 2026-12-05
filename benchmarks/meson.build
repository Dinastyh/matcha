matcha_bench_sources = files('spm.cpp')
matcha_bench_deps = [matcha_dep, benchmark_dep]
matcha_bench_args = []

cm = import('cmake')
dispatch = get_option('dispatch')
dispatch_isa = get_option('dispatch_isa')

ragel_prog = find_program('ragel', required: false)
cpp = meson.get_compiler('cpp')
boost_found = cpp.has_header('boost/version.hpp')

if ragel_prog.found() and boost_found
  vectorscan_build_type = 'Release'
  if get_option('buildtype') == 'debugoptimized'
    vectorscan_build_type = 'RelWithDebInfo'
  elif get_option('buildtype') == 'minsize'
    vectorscan_build_type = 'MinSizeRel'
  endif
  if get_option('buildtype') == 'debug'
    message('Vectorscan keeps its Release build in debug build dirs (upstream: fat runtime requires a release config)')
  endif

  vectorscan_defs = {
    'CMAKE_BUILD_TYPE': vectorscan_build_type,
    'BUILD_SHARED_LIBS': 'OFF',
    'BUILD_STATIC_LIBS': 'ON',
    'BUILD_UNIT': 'OFF',
    'BUILD_TOOLS': 'OFF',
    'BUILD_BENCHMARKS': 'OFF',
    'BUILD_EXAMPLES': 'OFF',
    'RAGEL': ragel_prog.full_path(),
  }

  if vectorscan_build_type == 'Release'
    vectorscan_defs += {
      'CMAKE_C_FLAGS_RELEASE': '-O2 -DNDEBUG',
      'CMAKE_CXX_FLAGS_RELEASE': '-O2 -DNDEBUG',
    }
  endif

  if dispatch in ['runtime', 'ifunc']
    vectorscan_defs += {'FAT_RUNTIME': 'ON', 'NO_SIMDE_IN_FAT': 'ON'}
  else
    vectorscan_defs += {'FAT_RUNTIME': 'OFF'}
    if host_machine.cpu_family() in ['x86', 'x86_64']
      if dispatch_isa == 'avx2'
        vectorscan_defs += {'BUILD_AVX2': 'ON'}
      elif dispatch_isa == 'avx512f'
        vectorscan_defs += {'BUILD_AVX512': 'ON'}
      endif
    endif
  endif

  vectorscan_opts = cm.subproject_options()
  vectorscan_opts.add_cmake_defines(vectorscan_defs)
  vectorscan_proj = cm.subproject('vectorscan', options: vectorscan_opts)
  matcha_bench_deps += [vectorscan_proj.dependency('hs')]
  matcha_bench_args += ['-DMATCHA_HAVE_VECTORSCAN']
  message('Vectorscan benchmark enabled (dispatch=@0@, dispatch_isa=@1@)'.format(dispatch, dispatch_isa))
else
  message('Vectorscan benchmark disabled: ragel found=@0@, boost headers found=@1@'.format(ragel_prog.found(), boost_found))
endif

sz_args = ['-DMATCHA_HAVE_STRINGZILLA']

if dispatch in ['runtime', 'ifunc']
  sz_args += ['-DSZ_DYNAMIC_DISPATCH=1']
else
  sz_args += ['-DSZ_DYNAMIC_DISPATCH=0']
  if host_machine.cpu_family() in ['x86', 'x86_64']
    if dispatch_isa == 'avx2'
      sz_args += ['-DSZ_USE_HASWELL=1', '-mavx2']
    elif dispatch_isa == 'avx512f'
      sz_args += ['-DSZ_USE_SKYLAKE=1', '-march=skylake-avx512']
    elif dispatch_isa == 'sse2'
      sz_args += ['-DSZ_USE_WESTMERE=1']
    else
      sz_args += ['-DSZ_USE_WESTMERE=0', '-DSZ_USE_HASWELL=0', '-DSZ_USE_SKYLAKE=0', '-DSZ_USE_ICELAKE=0', '-DSZ_USE_GOLDMONT=0']
    endif
  endif
endif

stringzilla_proj = subproject('stringzilla')
matcha_bench_deps += [stringzilla_proj.get_variable('stringzilla_dep')]
matcha_bench_args += sz_args
message('StringZilla benchmark enabled (dispatch=@0@, dispatch_isa=@1@)'.format(dispatch, dispatch_isa))

matcha_bench = executable(
  'matcha-bench',
  matcha_bench_sources,
  dependencies: matcha_bench_deps,
  cpp_args: matcha_bench_args,
  override_options: ['cpp_std=c++17'],
)

benchmark('SPM', matcha_bench, timeout: 600)
