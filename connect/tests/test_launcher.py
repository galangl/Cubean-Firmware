"""Key entry and process boundaries; no account, tunnel or roaster connections."""
import warnings
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

import connect_chatgpt as launcher


FAKE_KEY = 'sk-proj-ThisIsOnlyATest_NotAnAccountKey123'


@pytest.mark.parametrize('raw', ['', '   ', 'tunnel_abc123456', 'sk-test\x16paste',
                                 'sk-test\nsecondline', 'sk-test space', '"sk-quoted"',
                                 'sk-masked****', 'sk-truncated...', 'sk-unicodé'])
def test_bad_input_is_rejected_without_echo(raw):
    with pytest.raises(launcher.KeyEntryError) as result:
        launcher.validate_key(raw)
    if raw.strip():
        assert raw not in str(result.value)


def test_boundary_whitespace_is_removed_without_guessing_key_length():
    assert launcher.validate_key(' \r\n' + FAKE_KEY + '\r\n') == FAKE_KEY


def test_dialog_paste_replaces_existing_secret_and_can_cancel():
    dialog = launcher.KeyDialog.__new__(launcher.KeyDialog)
    dialog.root = Mock()
    dialog.root.clipboard_get.return_value = FAKE_KEY
    dialog.tk = SimpleNamespace(TclError=RuntimeError)
    dialog.value = Mock()
    dialog.entry = Mock()
    dialog.error = Mock()
    for _ in range(2):
        assert dialog.paste() == 'break'
    assert dialog.value.set.call_count == 2
    for call in dialog.value.set.call_args_list:
        assert call.args == (FAKE_KEY,)
    dialog.cancel()
    assert dialog.result is None
    dialog.value.set.assert_called_with('')
    dialog.root.destroy.assert_called_once()


def test_dialog_bad_clipboard_does_not_submit_or_echo():
    dialog = launcher.KeyDialog.__new__(launcher.KeyDialog)
    dialog.root = Mock()
    dialog.root.clipboard_get.side_effect = RuntimeError(FAKE_KEY)
    dialog.tk = SimpleNamespace(TclError=RuntimeError)
    dialog.error = Mock()
    dialog.value = Mock()
    dialog.paste()
    dialog.value.set.assert_not_called()
    assert FAKE_KEY not in dialog.error.set.call_args.args[0]
    dialog.root.destroy.assert_not_called()


def test_dialog_rejects_bad_entry_and_clears_field_after_success():
    dialog = launcher.KeyDialog.__new__(launcher.KeyDialog)
    dialog.root = Mock()
    dialog.value = Mock()
    dialog.error = Mock()
    dialog.value.get.return_value = FAKE_KEY + '\x16'
    dialog.submit()
    dialog.root.destroy.assert_not_called()
    assert FAKE_KEY not in dialog.error.set.call_args.args[0]
    dialog.value.get.return_value = FAKE_KEY
    dialog.submit()
    assert dialog.result == FAKE_KEY
    dialog.value.set.assert_called_with('')
    dialog.root.destroy.assert_called_once()


def test_new_key_overrides_environment_only_for_this_run(monkeypatch):
    monkeypatch.setattr(launcher.sys, 'platform', 'win32')
    prompt = Mock(return_value=FAKE_KEY)
    monkeypatch.setattr(launcher, 'prompt_windows_key', prompt)
    env = {'CONTROL_PLANE_API_KEY': 'sk-existing-value'}
    assert launcher.get_runtime_key(env) == 'sk-existing-value'
    prompt.assert_not_called()
    assert launcher.get_runtime_key(env, new_key=True) == FAKE_KEY
    assert env['CONTROL_PLANE_API_KEY'] == 'sk-existing-value'


def test_bad_environment_requires_explicit_replacement():
    with pytest.raises(launcher.KeyEntryError, match='--new-key'):
        launcher.get_runtime_key({'CONTROL_PLANE_API_KEY': FAKE_KEY + '"'})


def test_console_refuses_visible_fallback(monkeypatch):
    monkeypatch.setattr(launcher.sys.stdin, 'isatty', lambda: True)

    def cannot_hide(_prompt):
        warnings.warn('Hidden entry unavailable', launcher.getpass.GetPassWarning)
        pytest.fail('Visible-input fallback must never be reached')

    monkeypatch.setattr(launcher.getpass, 'getpass', cannot_hide)
    with pytest.raises(launcher.KeyEntryError, match='cannot hide'):
        launcher.get_runtime_key({}, console=True)


@pytest.mark.parametrize('doctor_exit,runtime_exit,expected_calls', [(2, 0, 1), (0, 0, 2), (0, 1, 2)])
def test_stages_keep_secret_out_of_arguments_and_failure_blocks_run(
        monkeypatch, capsys, doctor_exit, runtime_exit, expected_calls):
    monkeypatch.setenv('CONTROL_PLANE_API_KEY', FAKE_KEY)
    monkeypatch.setattr(launcher.shutil, 'which', lambda _name: 'fake-tunnel-client')
    runner = Mock(side_effect=[SimpleNamespace(returncode=doctor_exit),
                               SimpleNamespace(returncode=runtime_exit)])
    monkeypatch.setattr(launcher.subprocess, 'run', runner)
    assert launcher.main([]) == (doctor_exit or runtime_exit)
    assert runner.call_count == expected_calls
    for call in runner.call_args_list:
        assert all(FAKE_KEY not in str(arg) for arg in call.args[0])
        assert call.kwargs['env']['CONTROL_PLANE_API_KEY'] == FAKE_KEY
        assert call.kwargs['env'] is not launcher.os.environ
    out = capsys.readouterr()
    assert FAKE_KEY not in out.out + out.err
    if doctor_exit:
        assert 'optional codex_plugin SKIP does not block ChatGPT' in out.err
        assert runner.call_args.args[0][1] == 'doctor'


def test_cancel_starts_no_child_process(monkeypatch):
    monkeypatch.setattr(launcher.shutil, 'which', lambda _name: 'fake-tunnel-client')
    monkeypatch.setattr(launcher, 'get_runtime_key', lambda *_args, **_kwargs: None)
    runner = Mock()
    monkeypatch.setattr(launcher.subprocess, 'run', runner)
    assert launcher.main([]) == 1
    runner.assert_not_called()
