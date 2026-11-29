from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ReferenceTests(unittest.TestCase):
    def test_reference_current_and_every_example_present(self):
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        self.assertIn('# AngelScript API reference', content)
        self.assertIn('```angelscript', content)
        for section in ('Globals', 'Lifecycle callbacks', 'Vector3', 'GameObject', 'Input namespace'):
            self.assertIn('## ' + section, content)

    def test_runtime_scene_methods_covered(self):
        source = (ROOT / 'src/scripting/angel_runtime.cpp').read_text()
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        for declaration in re.findall(r'method\(\s*"(?:GameObject|Vector3)",\s*"([^"]+)"', source):
            name = re.search(r'(\w+)\(', declaration).group(1)
            self.assertIn(name, content)

    def test_release_ships_reference(self):
        workflow = (ROOT / '.github/workflows/release.yml').read_text()
        self.assertIn('cp -r build/docs "$package/docs"', workflow)
        self.assertIn('*.html', workflow)
        app = (ROOT / 'src/app/main.cpp').read_text()
        self.assertIn('openManual("scripting-reference.html")', app)
        self.assertIn('SDL_GetBasePath()', app)

    def test_new_runtime_contracts_are_documented(self):
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        for name in ('Awake', 'Start', 'Update', 'FixedUpdate', 'Destroy',
                     'isAlive', 'setActive', 'isButtonDown', 'isButtonPressed', 'isButtonReleased'):
            self.assertIn(name, content)
        self.assertIn('64 KiB', content)
        self.assertIn('trusted project source', content)

    def test_level_actions_use_file_menu(self):
        projects = (ROOT / 'docs/projects.md').read_text()
        self.assertIn('**File > New Level...**', projects)
        self.assertIn('**File > Save Level**', projects)
        self.assertNotIn('Project > Levels > New Level', projects)

    def test_prefab_and_cubemap_apis_documented(self):
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        self.assertIn('What is not bound', content)
        self.assertIn('prefab spawning', content)
        prefabs = (ROOT / 'docs/prefabs.md').read_text()
        self.assertIn('not a script constructor', prefabs)
        self.assertIn('Learn AngelScript', (ROOT / 'docs/learn-angelscript.md').read_text())
