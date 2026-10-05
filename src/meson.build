# Include dirs needed to build the library itself
utils_inc = include_directories('utils')
spm_inc = include_directories('spm')

matcha_internal_incs = [pub_inc, utils_inc, spm_inc]

# spm.c uses AVX2 intrinsics
matcha_c_args = []
if host_machine.cpu_family() in ['x86', 'x86_64']
  matcha_c_args += cc.get_supported_arguments('-mavx2')
endif

subdir('utils')
subdir('spm')

matcha_sources = [
  files('version.c'),
  utils_sources,
  spm_sources,
]
