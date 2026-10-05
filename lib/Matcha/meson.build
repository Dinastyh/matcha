# Single source of truth for versioning: the Meson project version.
# Generates Matcha/version.h next to the other public headers (build tree),
# and installs it under <includedir>/Matcha/.
version_parts = meson.project_version().split('.')
matcha_version_conf = configuration_data()
matcha_version_conf.set('PROJECT_VERSION', meson.project_version())
matcha_version_conf.set('MATCHA_MAJOR', version_parts.get(0, '0'))
matcha_version_conf.set('MATCHA_MINOR', version_parts.get(1, '0'))
matcha_version_conf.set('MATCHA_PATCH', version_parts.get(2, '0'))

matcha_version_h = configure_file(
  input: 'version.h.in',
  output: 'version.h',
  configuration: matcha_version_conf,
  install: true,
  install_dir: get_option('includedir') / 'Matcha',
)
