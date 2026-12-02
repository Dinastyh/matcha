# Include dirs needed to build the library itself
utils_inc = include_directories('utils')
spm_inc = include_directories('spm')

matcha_internal_incs = [pub_inc, utils_inc, spm_inc]

matcha_config_args = []
if not get_option('param_checks')
  matcha_config_args += ['-DMATCHA_NO_PARAM_CHECKS']
endif

subdir('utils')
subdir('spm')

matcha_sources = [
  files('version.c'),
  utils_sources,
  spm_sources,
]
