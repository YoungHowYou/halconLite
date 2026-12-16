"""Generate hrun fixtures for tuple operators."""
import csv
from pathlib import Path
from gen_operator_pilot import document

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    unary = {
        "abs", "sgn", "max", "min", "cumul", "median", "sum", "mean", "deviation",
        "uniq", "inverse", "sort", "sort_index", "number", "int", "real", "round",
        "fabs", "ceil", "floor", "sqrt", "cbrt", "exp", "exp2", "exp10", "log",
        "log2", "log10", "sin", "cos", "tan", "asin", "acos", "atan", "sinh",
        "cosh", "tanh", "asinh", "acosh", "atanh", "erf", "erfc", "lgamma",
        "tgamma", "rad", "deg", "neg",
    }
    binary = {
        "add", "sub", "mult", "div", "mod", "fmod", "pow", "min2", "max2",
        "atan2", "hypot", "ldexp",
    }
    compare = {
        "equal", "not_equal", "greater", "less", "greater_equal", "less_equal",
        "equal_elem", "not_equal_elem", "greater_elem", "less_elem",
        "greater_equal_elem", "less_equal_elem",
    }
    bitwise = {"band", "bor", "bxor", "and", "or", "xor"}
    selections = {
        "concat": "tuple_concat ([1,2], [3], Value)",
        "sort": "tuple_sort ([2,1,3], Value)",
        "sort_index": "tuple_sort_index ([2,1,3], Value)",
        "uniq": "tuple_uniq ([1,1,2], Value)",
        "gen_const": "tuple_gen_const (3, 7, Value)",
        "repeat": "tuple_repeat ([1,2], 3, Value)",
        "repeat_elem": "tuple_repeat_elem ([1,2], 2, Value)",
        "first_n": "tuple_first_n ([1,2,3], 2, Value)",
        "last_n": "tuple_last_n ([1,2,3], 2, Value)",
        "select": "tuple_select ([1,2,3], 1, Value)",
        "select_range": "tuple_select_range ([1,2,3], 1, 2, Value)",
        "select_mask": "tuple_select_mask ([1,2,3], [0,1,1], Value)",
        "select_rank": "tuple_select_rank ([1,3,2], 1, Value)",
        "remove": "tuple_remove ([1,2,3], 1, Value)",
        "find": "tuple_find ([1,2,3], 2, Value)",
        "find_first": "tuple_find_first ([1,2,3], 2, Value)",
        "find_last": "tuple_find_last ([1,2,3], 2, Value)",
        "union": "tuple_union ([1,2], [2,3], Value)",
        "intersection": "tuple_intersection ([1,2], [2,3], Value)",
        "difference": "tuple_difference ([1,2], [2,3], Value)",
        "symmdiff": "tuple_symmdiff ([1,2], [2,3], Value)",
        "bnot": "tuple_bnot (0, Value)",
        "lsh": "tuple_lsh ([1,2], 1, Value)",
        "rsh": "tuple_rsh ([2,4], 1, Value)",
        "not": "tuple_not (0, Value)",
        "strlen": "tuple_strlen ('abc', Value)",
        "chr": "tuple_chr (65, Value)",
        "chrt": "tuple_chrt ([65,66], Value)",
        "ord": "tuple_ord ('A', Value)",
        "ords": "tuple_ords ('AB', Value)",
        "str_bit_select": "tuple_str_bit_select ('abc', 1, Value)",
        "str_first_n": "tuple_str_first_n ('abcd', 2, Value)",
        "str_last_n": "tuple_str_last_n ('abcd', 2, Value)",
        "strchr": "tuple_strchr ('abc', 'b', Value)",
        "strrchr": "tuple_strrchr ('abcb', 'b', Value)",
        "strstr": "tuple_strstr ('abcd', 'bc', Value)",
        "strrstr": "tuple_strrstr ('abcbc', 'bc', Value)",
        "split": "tuple_split ('a,b', ',', Value)",
        "substr": "tuple_substr ('abcd', 1, 2, Value)",
        "join": "tuple_join (['a','b'], '-', Value)",
        "constant": "tuple_constant ('H_INT_MAX', Value)",
        "rand": "tuple_rand (10, Value)\n    tuple_min (Value, MinValue)\n    tuple_max (Value, MaxValue)",
        "regexp_select": "tuple_regexp_select ('abc123', '[0-9]+', Value)",
        "regexp_test": "tuple_regexp_test ('abc123', '[0-9]+', Value)",
        "regexp_replace": "tuple_regexp_replace ('abc123', '[0-9]+', 'X', Value)",
        "regexp_match": "tuple_regexp_match ('abc123', '[0-9]+', Value)",
        "environment": "tuple_environment ('PATH', Value)\n    tuple_strlen (Value, Length)",
        "string": "tuple_string (12.5, '.1f', Value)",
        "sem_type": "tuple_sem_type (1, Value)",
        "sem_type_elem": "tuple_sem_type_elem (1, Value)",
        "type": "tuple_type (1, Value)",
        "type_elem": "tuple_type_elem (1, Value)",
        "is_int": "tuple_is_int (1, Value)",
        "is_int_elem": "tuple_is_int_elem (1, Value)",
        "is_real": "tuple_is_real (1.0, Value)",
        "is_real_elem": "tuple_is_real_elem (1.0, Value)",
        "is_string": "tuple_is_string ('x', Value)",
        "is_string_elem": "tuple_is_string_elem ('x', Value)",
        "is_number": "tuple_is_number (1, Value)",
        "is_mixed": "tuple_is_mixed ([1,'x'], Value)",
        "is_serializable": "tuple_is_serializable (1, Value)",
        "is_serializable_elem": "tuple_is_serializable_elem (1, Value)",
        "is_nan_elem": "tuple_is_nan_elem (0, Value)",
        "is_handle": "tuple_is_handle (Dict, Value)",
        "is_handle_elem": "tuple_is_handle_elem (Dict, Value)",
        "is_valid_handle": "tuple_is_valid_handle (Dict, Value)",
    }
    for name in ("band", "bor", "bxor"):
        selections[name] = f"tuple_{name} ([1,2], [1,1], Value)"
    for name in ("and", "or", "xor"):
        selections[name] = f"tuple_{name} ([0,1], [1,1], Value)"
    generated = 0
    skipped = []
    for row in rows:
        name = row["name"]
        if not row["batch"].startswith(("01-", "02-")) or name in {"tuple_length", "tuple_string"}:
            continue
        short = name[len("tuple_"):]
        setup = []
        cleanup = ""
        if short in unary:
            value = "1.5" if short == "acosh" else "0.5"
            call = f"{name} ({value}, Value)"
        elif short in binary:
            call = f"{name} (5, 2, Value)" if short == "mod" else f"{name} (1.5, 2, Value)"
        elif short in compare:
            call = f"{name} ([1,2], [1,3], Value)"
        elif short in selections:
            call = selections[short]
        else:
            skipped.append(name)
            continue
        if short in {"is_handle", "is_handle_elem", "is_valid_handle"}:
            setup = ["create_dict (Dict)"]
            cleanup = "clear_handle (Dict)"
        check = "MinValue >= 0 and MaxValue < 1 and |Value| = 10" if short == "rand" else "|Value| > 0"
        text = document(setup, call, 10000, check, cleanup)
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} tuple fixtures, {len(skipped)} pending: {','.join(skipped)})")


if __name__ == "__main__":
    main()
