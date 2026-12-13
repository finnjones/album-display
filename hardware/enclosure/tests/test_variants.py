"""The owner's measurements are provisional. When one changes, the model must still build and
pass every check, or stop with a message that names a parameter."""

import dataclasses
import re

import pytest

from enclosure import assembly
from enclosure.params import Params

P = Params()
# names that cannot be mistaken for ordinary words in a sentence
FIELDS = [f.name for f in dataclasses.fields(Params) if "_" in f.name]


def names_a_parameter(message):
    return any(re.search(rf"(?<![A-Za-z0-9_]){re.escape(name)}(?![A-Za-z0-9_])", message) for name in FIELDS)


def test_the_parameter_name_check_is_not_fooled_by_ordinary_words():
    assert names_a_parameter("check foot_spacing 100.0 and inserts_photo")
    assert not names_a_parameter("the rib would recess into the clearance of the cover")
    assert not names_a_parameter("my_foot_spacing_x is not a parameter")


def passes_or_names_a_parameter(p):
    try:
        problems = assembly.check_all(p)
    except ValueError as e:
        assert names_a_parameter(str(e)), str(e)
        return "refused"
    assert problems == []
    return "built"


@pytest.mark.parametrize("input_header", ["A", "B"])
@pytest.mark.parametrize("down_edge", ["left", "right"])
def test_left_or_right_edge_down_builds_with_either_header(down_edge, input_header):
    p = dataclasses.replace(P, down_edge=down_edge, input_header=input_header)
    assert passes_or_names_a_parameter(p) == "built"


@pytest.mark.parametrize("down_edge, input_header", [("top", "A"), ("top", "B"), ("bottom", "A"), ("bottom", "B")])
def test_top_or_bottom_edge_down_is_refused_with_a_named_parameter(down_edge, input_header):
    p = dataclasses.replace(P, down_edge=down_edge, input_header=input_header)
    assert passes_or_names_a_parameter(p) == "refused"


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
