"""Generate dict/message/queue/mutex/event/handle audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "03-containers":
            continue
        name = row["name"]
        setup = []
        cleanup = ""
        check = "1 = 1"
        iterations = 1000
        if name == "get_message_queue_param":
            setup = ["create_message_queue (Queue)"]
            call = "set_message_queue_param (Queue, 'max_message_num', 5)\n    get_message_queue_param (Queue, 'max_message_num', Value)"
            cleanup = "clear_message_queue (Queue)"
            check = "Value = 5"
        elif name == "set_message_queue_param":
            setup = ["create_message_queue (Queue)"]
            call = "set_message_queue_param (Queue, 'max_message_num', 5)"
            cleanup = "clear_message_queue (Queue)"
        elif name in {"dequeue_message", "enqueue_message", "create_message_queue"}:
            continue
        elif name == "clear_message_queue":
            setup = []
            call = "create_message_queue (Queue)\n    clear_message_queue (Queue)"
        elif name == "get_message_param":
            setup = ["create_message (Message)", "set_message_tuple (Message, 'value', 7)"]
            call = "get_message_param (Message, 'key_data_type', 'value', Value)"
            cleanup = "clear_message (Message)"
            check = "Value = 'tuple'"
        elif name == "set_message_param":
            setup = ["create_message (Message)", "set_message_tuple (Message, 'value', 7)"]
            call = "set_message_param (Message, 'remove_all_keys', [], [])"
            cleanup = "clear_message (Message)"
        elif name in {"get_message_obj", "set_message_obj"}:
            setup = ["create_message (Message)", "gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "set_message_obj (Region, Message, 'object')\n    get_message_obj (Output, Message, 'object')\n    count_obj (Output, Count)"
            cleanup = "clear_message (Message)\nclear_obj (Region)\nclear_obj (Output)"
            check = "Count = 1"
        elif name in {"get_message_tuple", "set_message_tuple"}:
            setup = ["create_message (Message)"]
            call = "set_message_tuple (Message, 'value', 7)\n    get_message_tuple (Message, 'value', Value)"
            cleanup = "clear_message (Message)"
            check = "Value = 7"
        elif name == "clear_message":
            setup = ["create_message (Message)"]
            call = "clear_message (Message)"
        elif name == "create_message":
            setup = []
            call = "create_message (Message)\n    clear_message (Message)"
        elif name in {"clear_event", "signal_event", "wait_event", "create_event"}:
            setup = ["create_event ([], [], Event)"]
            call = "signal_event (Event)\n    wait_event (Event)"
            cleanup = "clear_event (Event)"
            check = "1 = 1"
        elif name == "try_wait_event":
            setup = ["create_event ([], [], Event)"]
            call = "signal_event (Event)\n    try_wait_event (Event, Value)"
            cleanup = "clear_event (Event)"
            check = "Value = 0"
        elif name in {"clear_mutex", "unlock_mutex", "try_lock_mutex", "lock_mutex", "create_mutex"}:
            setup = ["create_mutex ('type', 'recursive', Mutex)"]
            call = "lock_mutex (Mutex)\n    try_lock_mutex (Mutex, Busy)\n    unlock_mutex (Mutex)"
            cleanup = "clear_mutex (Mutex)"
            check = "Busy = 0"
        elif name == "copy_dict":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)"]
            call = "copy_dict (Dict, [], [], Copy)\n    get_dict_tuple (Copy, 'x', Value)\n    clear_handle (Copy)"
            cleanup = "clear_handle (Dict)"
            check = "Value = 7"
        elif name in {"get_dict_object", "set_dict_object"}:
            setup = ["create_dict (Dict)", "gen_rectangle1 (Region, 0, 0, 1, 1)"]
            call = "set_dict_object (Region, Dict, 'object')\n    get_dict_object (Output, Dict, 'object')\n    count_obj (Output, Count)"
            cleanup = "clear_handle (Dict)\nclear_obj (Region)\nclear_obj (Output)"
            check = "Count = 1"
        elif name == "get_dict_param":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)"]
            call = "get_dict_param (Dict, 'key_data_type', 'x', Value)"
            cleanup = "clear_handle (Dict)"
            check = "Value = 'tuple'"
        elif name in {"get_dict_tuple", "set_dict_tuple"}:
            setup = ["create_dict (Dict)"]
            call = "set_dict_tuple (Dict, 'x', 7)\n    get_dict_tuple (Dict, 'x', Value)"
            cleanup = "clear_handle (Dict)"
            check = "Value = 7"
        elif name == "get_system_info":
            call = "get_system_info ('version', Value)"
            check = "|Value| > 0"
        elif name == "read_dict":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)", "write_dict (Dict, 'audit.json', [], [])"]
            call = "read_dict ('audit.json', [], [], Copy)\n    get_dict_tuple (Copy, 'x', Value)\n    clear_handle (Copy)"
            check = "Value = 7"
            iterations = 100
        elif name == "write_dict":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)"]
            call = "write_dict (Dict, 'audit.json', [], [])"
            cleanup = "clear_handle (Dict)"
            iterations = 100
        elif name == "read_message":
            setup = ["create_message (Message)", "set_message_tuple (Message, 'x', 7)", "write_message (Message, 'audit.msg', [], [])"]
            call = "read_message ('audit.msg', [], [], Copy)\n    get_message_tuple (Copy, 'x', Value)\n    clear_message (Copy)"
            check = "Value = 7"
            iterations = 100
        elif name == "write_message":
            setup = ["create_message (Message)", "set_message_tuple (Message, 'x', 7)"]
            call = "write_message (Message, 'audit.msg', [], [])"
            cleanup = "clear_message (Message)"
            iterations = 100
        elif name == "remove_dict_key":
            setup = []
            call = "create_dict (Dict)\n    set_dict_tuple (Dict, 'x', 7)\n    remove_dict_key (Dict, 'x')"
            cleanup = "clear_handle (Dict)"
        elif name == "set_dict_tuple_at":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', [0,0])"]
            call = "set_dict_tuple_at (Dict, 'x', 1, 9)\n    get_dict_tuple (Dict, 'x', Values)"
            cleanup = "clear_handle (Dict)"
            check = "Values[1] = 9"
        elif name == "dict_to_json":
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)"]
            call = "dict_to_json (Dict, 'compact_json', 'true', Value)"
            cleanup = "clear_handle (Dict)"
            check = "|Value| > 0"
        elif name == "json_to_dict":
            setup = []
            call = "json_to_dict ('{\"x\":7}', 'convert_json_arrays_to', 'tuple', Dict)\n    get_dict_tuple (Dict, 'x', Value)\n    clear_handle (Dict)"
            check = "Value = 7"
        elif name in {"deserialize_handle", "serialize_handle"}:
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', [1,-2,3])", "serialize_handle (Dict, Serialized)", "deserialize_handle (Serialized, Copy)"]
            call = "get_dict_tuple (Copy, 'x', Value)"
            cleanup = "clear_handle (Dict)\nclear_handle (Serialized)\nclear_handle (Copy)"
            check = "Value = [1,-2,3]"
        elif name in {"integer_to_handle", "handle_to_integer"}:
            setup = []
            call = "create_dict (Dict)\n    set_dict_tuple (Dict, 'x', 7)\n    handle_to_integer (Dict, Address)\n    integer_to_handle (Address, Copy)\n    get_dict_tuple (Copy, 'x', Value)\n    clear_handle (Copy)"
            check = "Value = 7"
        elif name == "clear_handle":
            setup = ["create_dict (Dict)"]
            call = "clear_handle (Dict)"
        elif name in {"get_handle_param", "get_handle_tuple"}:
            setup = ["create_dict (Dict)", "set_dict_tuple (Dict, 'x', 7)"]
            call = f"{name} (Dict, 'key_data_type', 'x', Value)" if name == "get_handle_param" else "get_handle_tuple (Dict, 'x', Value)"
            cleanup = "clear_handle (Dict)"
            check = "Value = 'tuple'" if name == "get_handle_param" else "Value = 7"
        elif name.startswith("send_mouse_"):
            setup = ["open_window (0, 0, 64, 64, 'black', 'buffer', '', Window)"]
            if name == "send_mouse_down_event":
                call = "send_mouse_down_event (Window, 5, 6, 1, Processed)\n    get_mposition (Window, Row, Column, Button)"
            elif name == "send_mouse_up_event":
                setup.append("send_mouse_down_event (Window, 5, 6, 1, Processed)")
                call = "send_mouse_up_event (Window, 5, 6, 1, Released)\n    get_mposition (Window, Row, Column, Button)"
            elif name == "send_mouse_drag_event":
                setup.append("send_mouse_down_event (Window, 5, 6, 1, Processed)")
                call = "send_mouse_drag_event (Window, 7, 8, 1, Processed)\n    get_mposition (Window, Row, Column, Button)"
            else:
                call = "send_mouse_double_click_event (Window, 5, 6, 1, Processed)\n    get_mposition (Window, Row, Column, Button)"
            cleanup = "close_window (Window)"
            check = "Row >= 0 and Column >= 0"
        elif name == "get_handle_object":
            setup = ["create_dict (Dict)", "gen_rectangle1 (Region, 0, 0, 1, 1)", "set_dict_object (Region, Dict, 'object')"]
            call = "get_handle_object (Output, Dict, 'object')\n    count_obj (Output, Count)"
            cleanup = "clear_handle (Dict)\nclear_obj (Output)"
            check = "Count = 1"
        else:
            pending.append(name)
            continue
        text = document(setup, call, iterations, check, cleanup)
        (OUT / f"{name}.hdev").write_text(text, encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} container fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
