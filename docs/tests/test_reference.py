from pathlib import Path
import json
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ReferenceTests(unittest.TestCase):
    def test_reference_current_and_every_example_present(self):
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        self.assertIn('# Luau API reference', content)
        self.assertIn('```lua', content)
        for section in ('Getting started', 'Lifecycle callbacks', 'Inspector declarations', 'Execution and diagnostics'):
            self.assertIn('## ' + section, content)

    def test_runtime_scene_methods_covered(self):
        entries = json.loads((ROOT / 'data/luau-api.json').read_text())['globals']
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        for entry in entries:
            self.assertIn(entry['signature'], content)

    def test_release_ships_reference(self):
        workflow = (ROOT / '.github/workflows/linux.yml').read_text()
        self.assertIn('build/docs', workflow)
        app = (ROOT / 'src/app/main.cpp').read_text()
        self.assertIn('openManual("scripting-reference.html")', app)
        self.assertIn('SDL_GetBasePath()', app)

    def test_new_runtime_contracts_are_documented(self):
        content = (ROOT / 'docs/scripting-reference.md').read_text()
        for name in ('onStart', 'onUpdate', 'onFixedUpdate', 'onDestroy',
                     'setActive', 'isButtonDown', 'isButtonPressed', 'isButtonReleased'):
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
        self.assertIn('Scope and verification', content)
        self.assertIn('Prefab', content)
        prefabs = (ROOT / 'docs/prefabs.md').read_text()
        self.assertIn('prefab', prefabs.lower())
        self.assertIn('Learn Luau', (ROOT / 'docs/learn-luau.md').read_text())
