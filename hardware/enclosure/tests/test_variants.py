"""The owner's measurements are provisional. When one changes, the model must still build and
pass every check, or stop with a message that names a parameter."""

import dataclasses

import pytest

from enclosure import assembly
from enclosure.params import Params

P = Params()
FIELDS = [f.name for f in dataclasses.fields(Params)]


def passes_or_names_a_parameter(p):
    try:
        problems = assembly.check_all(p)
    except ValueError as e:
        assert any(name in str(e) for name in FIELDS), str(e)
        return "refused"
    assert problems == []
    return "built"


@pytest.mark.parametrize("input_header", ["A", "B"])
@pytest.mark.parametrize("down_edge", ["left", "right", "top", "bottom"])
def test_variant_builds_and_passes(down_edge, input_header):
    passes_or_names_a_parameter(dataclasses.replace(P, down_edge=down_edge, input_header=input_header))


def test_the_default_and_its_mirror_do_build():
    for edge in ("left", "right"):
        assert passes_or_names_a_parameter(dataclasses.replace(P, down_edge=edge)) == "built"


@pytest.mark.parametrize("shift", [2.0, -2.0])
def test_inserts_shifted_2mm_still_pass(shift):
    moved = tuple((L + shift if 20 < L < 172 else L, T + shift if 20 < T < 172 else T) for L, T in P.inserts_photo)
    assert passes_or_names_a_parameter(dataclasses.replace(P, inserts_photo=moved)) == "built"


def test_headers_shifted_2mm_pass_or_name_a_parameter():
    p = dataclasses.replace(P, header_a_photo=(62.0, 46.0), header_b_photo=(58.0, 151.0), power_header_photo=(124.0, 121.0))
    passes_or_names_a_parameter(p)


def test_larger_power_board_passes_or_names_parameter():
    passes_or_names_a_parameter(dataclasses.replace(P, power_board_size=(40.0, 30.0, 15.0)))


def test_taller_wiring_with_a_deeper_cover_passes():
    p = dataclasses.replace(P, jumper_plug_h=20.0, esp32_size=(54.0, 28.0, 27.0), cover_h=32.0)
    assert passes_or_names_a_parameter(p) == "built"


def test_bottom_edge_down_builds_once_the_feet_are_moved_closer():
    # the README says this orientation needs only foot_spacing changed
    p = dataclasses.replace(P, down_edge="bottom", input_header="A", foot_spacing=90.0)
    assert passes_or_names_a_parameter(p) == "built"
