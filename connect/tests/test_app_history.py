"""Native app exports: independent of the VIEWE SD recorder."""
import json

import pytest

from cubean_roast_mcp.sd_history import app_history, parse_roast


@pytest.fixture
def export():
    return dict(
        deviceInfo={"model": "roaster.skywalker.cubean"},
        version="1.0.2", temperatureUnit="C", sampleInterval=1,
        beanList=[dict(beanName="Test lot")], notes="Review this",
        roastContext=dict(greenBeanWeight=dict(value=180, unit="g"),
                          roastedBeanWeight=dict(value=157.5, unit="g")),
        eventList=[dict(event=k, time=t, temperature=110+t/2)
                   for k, t in ((1, 1), (2, 11), (3, 51), (4, 91), (8, 121))],
        dataList=[dict(duration=i, bt=110+i/2, channelSnapshots={"primary_device_bt": 20},
                       sampleMeta=dict(sampleState="fresh"), ror=30, rorTempUnit="C",
                       rorPeriodSeconds=60, roasterParams=[dict(key=k, value=v) for k, v in
                                                        (("FC", 65), ("RC", 100), ("HP", 47))])
                  for i in range(-1, 124)])


def parse(raw):
    return parse_roast(json.dumps(raw).encode(), "example.json")


def test_native_and_legacy_review_same_roast(export):
    r = parse(export)
    src = r['source']
    assert src['duration'] == 120 and len(r['samples']) == 121
    assert src['precharge_samples'] == src['postdrop_samples'] == 2
    assert src['milestones'] == {"Charge": 0, "Turning point": 10, "Dry end": 50,
                                  "FC start": 90, "Drop": 120}
    assert src['development_s'] == 30 and src['development_pct'] == 25
    assert src['loss_pct'] == 12.5 and r['batch']['weight'] == 180
    assert r['samples'][90] == [90, 155.5, 30, 47, 65, 100, None, 2]
    assert not src['draft_blocked'] and not src['cooling_recorded']
    legacy, _ = app_history(export)
    assert parse(legacy)['id'] == r['id']


@pytest.mark.parametrize("issue", ["stale", "gap", "absent_bt"])
def test_incomplete_history_is_review_only(export, issue):
    if issue == "gap":
        del export["dataList"][11]
    elif issue == "absent_bt":
        del export["dataList"][11]["bt"]
    else:
        export["dataList"][11]["sampleMeta"]["sampleState"] = "stale"
    r = parse(export)
    assert r["source"]["draft_blocked"]
    if issue == "absent_bt":
        assert r["samples"][9][1] is None


@pytest.mark.parametrize("issue", ["other_model", "fahrenheit", "no_drop", "second_charge",
                                    "duplicate_second", "missing_heat", "ror_units"])
def test_invalid_exports_rejected(export, issue):
    if issue == "other_model":
        export["deviceInfo"]["model"] = "other"
    elif issue == "fahrenheit":
        export["temperatureUnit"] = "F"
    elif issue == "no_drop":
        export["eventList"].pop()
    elif issue == "second_charge":
        export["eventList"].append(dict(event=1, time=4))
    elif issue == "duplicate_second":
        export["dataList"][20]["duration"] -= 1
    elif issue == "missing_heat":
        export["dataList"][20]["roasterParams"].pop()
    else:
        export["dataList"][20]["rorPeriodSeconds"] = 1
    with pytest.raises(ValueError):
        parse(export)
