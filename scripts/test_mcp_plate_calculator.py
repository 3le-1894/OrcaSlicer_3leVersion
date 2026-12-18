"""Exercise the calculator host with synthetic native snapshots and temporary G-code.

No native GUI/plugin, live profile, network request or printer is accessed.
"""
import copy
from importlib.machinery import SourceFileLoader
import importlib.util
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'tools/3le-maintenance/orca-print-calculator/source/orca_print_calculator'
pkg = types.ModuleType('plate_calculator_fixture')
pkg.__path__ = [str(SOURCE)]
sys.modules[pkg.__name__] = pkg
orca = types.ModuleType('orca')
orca.host = types.SimpleNamespace()
sys.modules['orca'] = orca
for name in ('core', 'host'):
    spec = importlib.util.spec_from_file_location(pkg.__name__ + '.' + name, SOURCE / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    setattr(pkg, name, module)
host_module = pkg.host


class PlateCalculatorTests(unittest.TestCase):
    def test_calculator_registers_without_requesting_permissions_at_startup(self):
        name = pkg.__name__ + ".registration"
        loader = SourceFileLoader(name, str(SOURCE / "__init__.py"))
        spec = importlib.util.spec_from_loader(name, loader, is_package=False)
        registration = importlib.util.module_from_spec(spec)
        request_permissions = Mock()
        register_capability = Mock()
        with patch.multiple(orca, create=True, base=object, plugin=lambda cls: cls,
                            pages=types.SimpleNamespace(PagesPluginCapabilityBase=object),
                            request_permissions=request_permissions, register_capability=register_capability):
            spec.loader.exec_module(registration)
            registration.PrintCalculator().register_capabilities()
        request_permissions.assert_not_called()
        register_capability.assert_called_once_with(registration.CalculatorPage)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='orca-plate-calculator-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        host_module.TEMP_MODEL_DIR = str(self.root)
        self.selected = 0
        self.snap = dict(busy=False, epoch='5', model='10', generation='1',
                         printer='Synthetic Artemis', printer_model='Synthetic',
                         filaments=['PLA'], project='Synthetic.3mf', plates=[])
        for index, (minutes, grams) in enumerate(((10, 5), (20, 10), (30, 15))):
            path = self.root / ('plate%d.gcode' % index)
            self.write(path, minutes, grams)
            self.snap['plates'].append(dict(id=str(101 + index), index=index, valid=True, path=str(path)))
        orca.host.calculator_snapshot = lambda: copy.deepcopy(self.snap)
        orca.host.model = lambda: types.SimpleNamespace(current_plate_index=lambda: self.selected)
        self.host = host_module.Host('fixture')
        self.host.preset_slots = lambda: []

    @staticmethod
    def write(path, minutes, grams):
        path.write_text('; estimated printing time (normal mode) = %dm\n; filament used [g] = %s\n' % (minutes, grams))

    @staticmethod
    def quantities(state):
        return {p['nativeId']: (p['seconds'], sum(s['grams'] for s in p['slots'])) for p in state['plates']}

    def test_selection_preserves_all_three_plate_rows_and_project_identity(self):
        initial = self.host.native_state()
        self.selected = 2
        after = self.host.native_state()
        self.assertEqual(after['project'], initial['project'])
        self.assertEqual(after['plates'], initial['plates'])
        self.assertEqual(self.quantities(after), {'101': (600, 5), '102': (1200, 10), '103': (1800, 15)})

    def test_fresh_completion_changes_only_the_matching_plate_quantities(self):
        initial = self.host.native_state()
        self.selected = 0  # The completed file belongs to a different plate.
        self.write(Path(self.snap['plates'][1]['path']), 25, 12)
        self.snap['generation'] = '2'
        after = self.host.native_state()
        expected = self.quantities(initial)
        expected['102'] = (1500, 12)
        self.assertEqual(self.quantities(after), expected)
        self.assertEqual(after['project'], initial['project'])

    def test_cached_invalid_plate_is_retained_as_stale(self):
        initial = self.host.native_state()
        self.snap['plates'][0]['valid'] = False
        after = self.host.native_state()
        self.assertEqual(self.quantities(after), self.quantities(initial))
        self.assertTrue(after['plates'][0]['stale'])

    def test_busy_selection_transaction_does_not_clear_cached_rows(self):
        self.host.native_state()
        cache = copy.deepcopy(self.host.native_cache)
        self.snap['busy'] = True
        self.assertEqual(self.host.native_state(), {'supported': True, 'busy': True})
        self.assertEqual(self.host.native_cache, cache)

    def test_nested_transaction_rejects_mixed_snapshot_without_publishing_it(self):
        self.host.native_state()
        cache = copy.deepcopy(self.host.native_cache)
        calls = []
        def query():
            calls.append(True)
            return copy.deepcopy(self.snap) if len(calls) == 1 else {'busy': True}
        orca.host.calculator_snapshot = query
        with self.assertRaises(pkg.core.CoreError) as raised:
            self.host.native_state()
        self.assertEqual(raised.exception.code, 'stale')
        self.assertEqual(self.host.native_cache, cache)

    def test_plate_reordering_uses_stable_ids_for_cached_statistics(self):
        initial = self.host.native_state()
        self.snap['plates'].reverse()
        for index, item in enumerate(self.snap['plates']):
            item['index'] = index
        after = self.host.native_state()
        self.assertEqual(self.quantities(after), self.quantities(initial))
        self.assertEqual(after['plates'][0]['nativeId'], '103')
        self.assertEqual(after['plates'][0]['index'], 0)

    def test_known_completion_path_wins_over_current_selection(self):
        path = self.snap['plates'][1]['path']
        self.host.path_index[path] = 1
        self.selected = 2
        self.assertEqual(self.host.plate_for(path), 1)
        self.assertEqual(self.host.path_index[path], 1)


if __name__ == '__main__':
    unittest.main(verbosity=2)
