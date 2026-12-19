project(
  'jellyfin-tv',
  'cpp',
  version: '0.1.0',
  default_options: [
    'cpp_std=c++20',
    'warning_level=2',
    'buildtype=release',
  ]
)

qt6 = import('qt6')
fs = import('fs')
cpp = meson.get_compiler('cpp')

qt6_deps = dependency('qt6', modules: [
  'Core',
  'Gui',
  'Quick',
  'QuickControls2',
  'Network',
  'WebSockets',
  'Svg',
])
qt6_test_dep = dependency('qt6', modules: ['Test'])
mpv_dep = dependency('mpv')
threads_dep = dependency('threads')

mpvqt_dep = dependency('MpvQt', method: 'cmake', modules: ['MpvQt::MpvQt'], required: false)
if not mpvqt_dep.found()
  if host_machine.system() == 'windows'
    mpvqt_lib = cpp.find_library('MpvQt', dirs: [
      get_option('prefix') / 'lib',
      'C:/msys64/ucrt64/lib',
      'C:/msys64/clangarm64/lib',
      'C:/msys64/mingw64/lib',
    ])
    mpvqt_dep = declare_dependency(
      dependencies: [mpvqt_lib],
      include_directories: include_directories(get_option('prefix') / 'include/MpvQt'),
    )
  else
    mpvqt_lib = cpp.find_library('MpvQt', dirs: ['/usr/lib', '/usr/local/lib'])
    mpvqt_dep = declare_dependency(
      dependencies: [mpvqt_lib],
      include_directories: include_directories('/usr/include/MpvQt'),
    )
  endif
endif

platform_deps = []
if host_machine.system() == 'windows'
  platform_deps += [
    cpp.find_library('user32'),
    cpp.find_library('shell32'),
  ]
endif

inc_src = include_directories('src')
inc_dirs = [inc_src]

enable_win_ai = (
  host_machine.system() == 'windows'
  and host_machine.cpu_family() == 'x86_64'
  and fs.is_file('deps-win-ort/include/onnxruntime_c_api.h')
)

extra_qt_deps = []
extra_cpp_args = ['-DJELLYFIN_TV_SHADER_DIR="' + get_option('prefix') / get_option('datadir') / 'jellyfin-tv/shaders"']

moc_headers = [
  'src/core/AppConfig.hpp',
  'src/core/ImageCache.hpp',
  'src/core/JellyfinClient.hpp',
  'src/player/PresetManager.hpp',
  'src/player/SegmentMatcher.hpp',
  'src/player/MpvPlayerItem.hpp',
  'src/player/PlaybackController.hpp',
  'src/system/AiModelManager.hpp',
  'src/system/DisplayModeController.hpp',
  'src/system/LosslessScalingController.hpp',
]

if host_machine.system() == 'linux'
  extra_qt_deps += [dependency('qt6', modules: ['DBus'])]
  moc_headers += ['src/system/MprisController.hpp']
endif

moc_files = qt6.compile_moc(
  headers: moc_headers,
  include_directories: inc_src,
  dependencies: [qt6_deps, mpvqt_dep, mpv_dep] + extra_qt_deps,
)

res_files = qt6.compile_resources(
  name: 'jellyfin_tv_resources',
  sources: ['resources.qrc'],
)

core_sources = [
  'src/core/AppConfig.cpp',
  'src/core/ImageCache.cpp',
  'src/core/JellyfinClient.cpp',
  'src/player/PresetManager.cpp',
  'src/player/SegmentMatcher.cpp',
  'src/player/MpvPlayerItem.cpp',
  'src/player/PlaybackController.cpp',
  'src/system/AiModelManager.cpp',
  'src/system/DisplayModeController.cpp',
  'src/system/LosslessScalingController.cpp',
]

if host_machine.system() == 'linux'
  core_sources += ['src/system/MprisController.cpp']
endif

if enable_win_ai
  extra_qt_deps += [dependency('qt6', modules: ['OpenGL'])]
  inc_dirs += [include_directories('deps-win-ort/include')]
  extra_cpp_args += ['-DJELLYFIN_TV_HAS_ONNXRUNTIME=1']
  core_sources += [
    'src/player/OnnxDirectMlEngine.cpp',
    'src/player/WinAiRenderer.cpp',
  ]
endif

win_res = []
if host_machine.system() == 'windows'
  windows = import('windows')
  win_res = windows.compile_resources(
    'resources/jellyfin-tv.rc',
    depend_files: ['resources/jellyfin-tv.ico'],
  )
endif

executable(
  'jellyfin-tv',
  ['src/main.cpp'] + core_sources + moc_files + res_files + win_res,
  include_directories: inc_dirs,
  dependencies: [qt6_deps, mpv_dep, mpvqt_dep, threads_dep] + platform_deps + extra_qt_deps,
  cpp_args: extra_cpp_args,
  win_subsystem: host_machine.system() == 'windows' ? 'windows' : 'console',
  install: true,
)

install_subdir(
  'shaders',
  install_dir: get_option('datadir') / 'jellyfin-tv',
)

# Unit tests (pure logic modules)
moc_presets_test = qt6.compile_moc(
  headers: ['src/player/PresetManager.hpp', 'tests/test_presets.hpp'],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep],
)
test_presets_exe = executable(
  'test_presets',
  ['tests/test_presets.cpp', 'src/player/PresetManager.cpp', moc_presets_test],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep],
)
test('presets', test_presets_exe)

moc_segments_test = qt6.compile_moc(
  headers: ['src/player/SegmentMatcher.hpp', 'tests/test_segments.hpp'],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep],
)
test_segments_exe = executable(
  'test_segments',
  ['tests/test_segments.cpp', 'src/player/SegmentMatcher.cpp', moc_segments_test],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep],
)
test('segments', test_segments_exe)

moc_display_test = qt6.compile_moc(
  headers: ['src/core/AppConfig.hpp', 'src/system/DisplayModeController.hpp', 'tests/test_display_mode.hpp'],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep],
)
test_display_exe = executable(
  'test_display_mode',
  ['tests/test_display_mode.cpp', 'src/system/DisplayModeController.cpp', 'src/core/AppConfig.cpp', moc_display_test],
  include_directories: inc_src,
  dependencies: [qt6_deps, qt6_test_dep] + platform_deps,
)
test('display_mode', test_display_exe)
