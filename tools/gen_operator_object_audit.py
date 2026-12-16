"""Generate object/image/system operator audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "04-image-object":
            continue
        name = row["name"]
        setup = []
        cleanup = ""
        check = "1 = 1"
        iterations = 1000
        if name == "wait_seconds":
            call = "wait_seconds (0.001)"
        elif name == "set_system":
            call = "set_system ('thread_num', 1)\n    get_system ('thread_num', Value)"
            check = "Value = 1"
        elif name == "set_check":
            call = "set_check ('none')"
        elif name == "reset_obj_db":
            setup = ["gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "reset_obj_db (512, 512, 3)\n    count_obj (Region, Count)"
            check = "Count = 1"
        elif name == "get_system":
            call = "get_system ('version', Value)"
            check = "|Value| > 0"
        elif name == "get_error_text":
            call = "get_error_text (1201, Value)"
            check = "|Value| > 0"
        elif name == "count_seconds":
            call = "count_seconds (Value)"
        elif name == "get_extended_error_info":
            call = "get_extended_error_info (OperatorName, ErrorCode, ErrorMessage)"
        elif name == "set_grayval":
            setup = [f"read_image (FullImage, '{IMAGE}')", "crop_rectangle1 (FullImage, Image, 100, 100, 101, 101)"]
            call = "set_grayval (Image, 0, 0, 7)\n    get_grayval (Image, 0, 0, Value)"
            check = "Value = [7,7,7]"
        elif name == "obj_to_integer":
            setup = ["gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "obj_to_integer (Region, 1, 1, Value)"
        elif name == "copy_obj":
            setup = ["gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "copy_obj (Region, Copy, 1, 1)\n    count_obj (Copy, Count)"
            check = "Count = 1"
        elif name == "concat_obj":
            setup = ["gen_rectangle1 (A, 0, 0, 1, 1)", "gen_rectangle1 (B, 2, 2, 3, 3)", "concat_obj (A, B, Objects)"]
            call = "count_obj (Objects, Count)"
            check = "Count = 2"
        elif name == "clear_obj":
            call = "clear_once ()"
            check = "1 = 1"
        elif name == "copy_image":
            continue
        elif name == "select_obj":
            setup = ["gen_rectangle1 (A, 0, 0, 1, 1)", "gen_rectangle1 (B, 2, 2, 3, 3)", "concat_obj (A, B, Objects)"]
            call = "select_obj (Objects, Selected, 1)\n    count_obj (Selected, Count)"
            check = "Count = 1"
        elif name == "count_obj":
            setup = ["gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "count_obj (Region, Count)"
            check = "Count = 1"
        elif name == "get_obj_class":
            setup = ["gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "get_obj_class (Region, Value)"
            check = "Value = 'region'"
        elif name == "gen_rectangle2":
            call = "gen_rectangle2 (Region, 0, 0, 0, 5, 5)\n    area_center (Region, Area, Row, Column)"
            check = "Area > 0"
        elif name == "gen_rectangle1":
            call = "gen_rectangle1 (Region, 0, 0, 1, 1)\n    area_center (Region, Area, Row, Column)"
            check = "Area = 4"
        elif name == "gen_image_const":
            continue
        elif name == "gen_circle":
            call = "gen_circle (Region, 0, 0, 2)\n    area_center (Region, Area, Row, Column)"
            check = "Area > 0"
        elif name == "gen_empty_obj":
            call = "gen_empty_obj (Object)\n    count_obj (Object, Count)"
            check = "Count = 0"
        elif name == "get_image_pointer1":
            setup = [f"read_image (Image, '{IMAGE}')", "access_channel (Image, Channel, 1)"]
            call = "get_image_pointer1 (Channel, Pointer, Type, Width, Height)"
            check = "Width = 6464 and Height = 4852"
        elif name == "get_image_pointer3":
            setup = [f"read_image (Image, '{IMAGE}')"]
            call = "get_image_pointer3 (Image, PointerR, PointerG, PointerB, Type, Width, Height)"
            check = "Width = 6464 and Height = 4852"
        elif name == "get_image_type":
            setup = [f"read_image (Image, '{IMAGE}')"]
            call = "get_image_type (Image, Value)"
            check = "Value = 'byte'"
        elif name == "get_image_size":
            continue
        elif name == "get_grayval":
            setup = [f"read_image (Image, '{IMAGE}')"]
            call = "get_grayval (Image, 0, 0, Value)"
            check = "|Value| = 3"
        elif name == "get_operator_name":
            call = "get_operator_name ('get_param_types', Value)"
            check = "Value = 'get_param_types'"
        elif name == "get_param_types":
            call = "get_param_types ('threshold', InType, OutType)"
            check = "|InType| = 2 and |OutType| = 0"
        elif name == "get_param_num":
            call = "get_param_num ('threshold', CName, InObj, OutObj, InCtrl, OutCtrl, Kind)"
            check = "InObj = 1 and OutObj = 1 and InCtrl = 2 and OutCtrl = 0"
        elif name == "get_param_names":
            call = "get_param_names ('threshold', InObj, OutObj, InCtrl, OutCtrl)"
            check = "InCtrl = ['MinGray','MaxGray']"
        elif name == "get_operator_info":
            call = "get_operator_info ('threshold', 'chapter', Value)"
            check = "|Value| > 0"
        elif name == "get_param_info":
            call = "get_param_info ('threshold', 'MinGray', 'default_value', Value)"
            check = "Value = 128"
        elif name == "get_keywords":
            call = "get_keywords ('get_param_types', Value)"
            check = "|Value| > 0"
        elif name == "get_chapter_info":
            call = "get_chapter_info ('Image', Value)"
            check = "|Value| > 0"
        elif name == "count_channels":
            setup = [f"read_image (Image, '{IMAGE}')"]
            call = "count_channels (Image, Value)"
            check = "Value = 3"
        elif name == "access_channel":
            setup = [f"read_image (Image, '{IMAGE}')", "access_channel (Image, LifetimeChannel, 2)", "clear_obj (Image)", f"read_image (SourceImage, '{IMAGE}')", "get_grayval (LifetimeChannel, 0, 0, LifetimeGray)"]
            call = "access_channel (SourceImage, Channel, 1)\n    count_channels (Channel, Count)"
            check = "Count = 1 and |LifetimeGray| = 1"
        elif name == "crop_rectangle1":
            setup = [f"read_image (FullImage, '{IMAGE}')"]
            call = "crop_rectangle1 (FullImage, Image, 100, 100, 101, 101)\n    count_channels (Image, Count)"
            check = "Count = 3"
        elif name in {"change_domain", "reduce_domain"}:
            setup = [f"read_image (FullImage, '{IMAGE}')", "crop_rectangle1 (FullImage, Image, 100, 100, 101, 101)", "gen_rectangle1 (Rectangle, 0, 0, 4, 4)"]
            call = f"{name} (Image, Rectangle, Changed)\n    area_center (Changed, Area, Row, Column)\n    count_channels (Changed, Channels)"
            check = "Area = 25 and Channels = 3" if name == "change_domain" else "Area = 4 and Channels = 3"
        elif name == "get_domain":
            setup = [f"read_image (FullImage, '{IMAGE}')", "crop_rectangle1 (FullImage, Image, 100, 100, 101, 101)"]
            call = "get_domain (Image, Domain)\n    area_center (Domain, Area, Row, Column)"
            check = "Area = 4"
        elif name == "full_domain":
            setup = [f"read_image (FullImage, '{IMAGE}')", "crop_rectangle1 (FullImage, Image, 100, 100, 101, 101)"]
            call = "full_domain (Image, Full)\n    area_center (Full, Area, Row, Column)"
            check = "Area = 4"
        elif name == "write_string":
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)"]
            call = "write_string (Window, 'hello')"
            cleanup = "close_window (Window)"
        elif name in {"set_draw", "get_draw"}:
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)"]
            call = "set_draw (Window, 'margin')\n    get_draw (Window, Value)"
            cleanup = "close_window (Window)"
            check = "Value = 'margin'"
        elif name == "height_width_ratio":
            setup = ["gen_rectangle1 (Region, 0, 0, 9, 19)"]
            call = "height_width_ratio (Region, Height, Width, Ratio)"
            check = "Height = 10 and Width = 20 and Ratio = 0.5"
        elif name == "get_system_info":
            call = "get_system_info ('version', Value)"
            check = "|Value| > 0"
        elif name == "get_current_hthread_id":
            call = "get_current_hthread_id (Value)"
            check = "Value > 0"
        elif name in {"get_mposition", "get_mbutton"}:
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)", "send_mouse_down_event (Window, 5, 6, 1, Processed)"]
            if name == "get_mbutton":
                setup = ["global tuple Window", "open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)", "par_start<ClickThread> : click_later ()"]
                iterations = 10
            call = "get_mposition (Window, Row, Column, Button)" if name == "get_mposition" else "get_mbutton (Window, Row, Column, Button)"
            cleanup = "close_window (Window)" if name == "get_mposition" else "par_join (ClickThread)\nclose_window (Window)"
            check = "Row = 5 and Column = 6" if name == "get_mposition" else "Row = 5 and Column = 6 and Button = 1"
        else:
            pending.append(name)
            continue
        text = document(setup, call, iterations, check, cleanup)
        if name == "clear_obj":
            worker = ('<procedure name="clear_once"><interface/><body>\n'
                      '<l>gen_rectangle1 (Disposable, 0, 0, 1, 1)</l>\n'
                      '<l>clear_obj (Disposable)</l>\n'
                      '</body></procedure>\n')
            text = text.replace('<docu id="main">', worker + '<docu id="main">')
        elif name == "get_mbutton":
            worker = ('<procedure name="click_later"><interface/><body>\n'
                      '<l>global tuple Window</l>\n'
                      '<l>for ClickIndex := 0 to 999 by 1</l>\n'
                      '<l>    wait_seconds (0.001)</l>\n'
                      '<l>    send_mouse_down_event (Window, 5, 6, 1, Processed)</l>\n'
                      '<l>    send_mouse_up_event (Window, 5, 6, 1, Released)</l>\n'
                      '<l>endfor</l>\n'
                      '</body></procedure>\n')
            text = text.replace('<docu id="main">', worker + '<docu id="main">')
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} object fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
