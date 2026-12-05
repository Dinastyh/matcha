project(
  'matcha',
  'c',
  meson_version: '>= 1.3.0',
  version: '0.1.0',
  default_options: [
    'warning_level=3',
    'c_std=c23',
    'default_library=both',
    'optimization=2',
    'debug=false',
  ],
)

cc = meson.get_compiler('c')

# Public API headers
pub_inc = include_directories('lib')

matcha_sanitizer_args = []
matcha_sanitizer_link_args = []
sanitizers = get_option('sanitizers')
if sanitizers != 'none'
  matcha_sanitizer_args += ['-fsanitize=@0@'.format(sanitizers), '-fno-omit-frame-pointer', '-g']
  matcha_sanitizer_link_args += matcha_sanitizer_args
  if sanitizers.contains('memory')
    matcha_sanitizer_link_args += ['-Wl,-z,undefs']
  endif
endif

subdir('lib/Matcha') # generates Matcha/version.h from the project version

subdir('src')

matcha_lib = library(
  'matcha',
  matcha_sources,
  include_directories: matcha_internal_incs,
  c_args: matcha_config_args + ['-DMATCHA_BUILDING'] + matcha_sanitizer_args,
  gnu_symbol_visibility: 'hidden',
  version: meson.project_version(),
  soversion: '0',
  link_args: matcha_sanitizer_link_args,
  install: true,
)

install_headers(
  [
    'lib/Matcha/allocator.h',
    'lib/Matcha/err.h',
    'lib/Matcha/export.h',
    'lib/Matcha/matcha.h',
    'lib/Matcha/spm.h',
  ],
  subdir: 'Matcha',
)

matcha_dep = declare_dependency(
  include_directories: pub_inc,
  link_with: matcha_lib,
)

# Allow wrap/subproject consumers to dependency('matcha')
meson.override_dependency('matcha', matcha_dep)

pkg = import('pkgconfig')
pkg.generate(
  matcha_lib,
  filebase: 'matcha',
  description: 'Matcha pattern matching library',
)

# Consumer-facing headers must stay C11-compatible
c11_public_api = executable(
  'c11-public-api',
  files('tests/public_api_c11.c'),
  include_directories: pub_inc,
  link_with: matcha_lib,
  c_args: matcha_sanitizer_args,
  link_args: matcha_sanitizer_link_args,
  override_options: ['c_std=c11'],
)
test('c11-public-api', c11_public_api)

criterion = dependency('criterion', required: false)
if criterion.found()
  subdir('tests')
endif

benchmarks = get_option('benchmarks')
benchmark_dep = dependency('benchmark', required: benchmarks == 'enabled')
if benchmarks != 'disabled' and benchmark_dep.found()
  add_languages('cpp', required: true, native: false)
  subdir('benchmarks')
endif
