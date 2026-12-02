project(
  'stringzilla',
  'c',
  meson_version: '>= 1.3.0',
  default_options: ['warning_level=1'],
)

sz_args = ['-DSZ_DYNAMIC_DISPATCH=1', '-DSZ_AVOID_LIBC=0', '-DSZ_OVERRIDE_LIBC=0']
if host_machine.cpu_family() in ['x86', 'x86_64']
  sz_args += [
    '-DSZ_USE_WESTMERE=1',
    '-DSZ_USE_HASWELL=1',
    '-DSZ_USE_SKYLAKE=1',
    '-DSZ_USE_GOLDMONT=1',
    '-DSZ_USE_ICELAKE=1',
  ]
endif

stringzilla_lib = static_library(
  'stringzilla',
  files(
    'c/stringzilla/runtime.c',
    'c/stringzilla/compare.c',
    'c/stringzilla/memory.c',
    'c/stringzilla/hash.c',
    'c/stringzilla/cipher.c',
    'c/stringzilla/find.c',
    'c/stringzilla/sort.c',
    'c/stringzilla/intersect.c',
    'c/stringzilla/utf8_norm.c',
    'c/stringzilla/utf8_runes.c',
    'c/stringzilla/utf8_tokens.c',
    'c/stringzilla/utf8_wordbreaks.c',
    'c/stringzilla/utf8_graphemes.c',
    'c/stringzilla/utf8_sentences.c',
    'c/stringzilla/utf8_linebreaks.c',
    'c/stringzilla/utf8_uncased_fold.c',
    'c/stringzilla/utf8_uncased.c',
  ),
  include_directories: include_directories('include', 'c/stringzilla'),
  c_args: sz_args,
)

stringzilla_dep = declare_dependency(
  include_directories: include_directories('include'),
  link_with: stringzilla_lib,
)
