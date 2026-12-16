import io, os, re, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")

CPP_DIR = "include/halconcpp"

# Macros that are definitely defined for the MSVC x64 build we mirror.
# The released halconcpp.dll exports the legacy API as well (its symbol table
# contains abs_diff_image, HException::React and InstallHHandler), so the same
# macros are on here.
PREDEFINED = {"_WIN32", "_MSC_VER", "_MT", "__cplusplus", "HCPP_INT_OVERLOADS",
              "HCPP_USE_IOSTREAM", "HCPP_INTERFACE_VERSION_11", "HC_NO_LEGACY_WARNING",
              "HCPP_LEGACY_API", "HCPP_LEGACY_EXCEPTION",
              "HCPP_LEGACY_HANDLE_API",   # exports operator Hlong/HTuple, Detach, ...
              "_NATIVE_WCHAR_T_DEFINED"}  # exports HString::TextW and its cast
LEGACY = {"HCPP_LEGACY_NAMESPACE"}

def _eval_cond(expr, defined):
    e = expr.strip()
    e = re.sub(r'defined\s*\(\s*(\w+)\s*\)', lambda m: "1" if m.group(1) in defined else "0", e)
    e = re.sub(r'defined\s+(\w+)', lambda m: "1" if m.group(1) in defined else "0", e)
    e = e.replace("&&", " and ").replace("||", " or ")
    e = re.sub(r'!(?!=)', " not ", e)
    # substitute known numeric macros, leave the rest as 0
    e = re.sub(r'\b__cplusplus\b', "201703", e)
    e = re.sub(r'\b_MSC_VER\b', "1929", e)
    # a bare 1/0 produced above must not be rewritten again
    e = re.sub(r'\b(\w+)\b',
               lambda m: m.group(1) if (m.group(1) in ("and", "or", "not")
                                        or m.group(1).isdigit())
               else ("1" if m.group(1) in defined else "0"), e)
    try:
        return bool(eval(e, {"__builtins__": {}}, {}))
    except Exception:
        return True  # keep the block when in doubt

def strip_comments_and_preproc(t):
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S)
    t = re.sub(r'//[^\n]*', ' ', t)
    defined = set(PREDEFINED)
    out = []
    stack = []  # list of (parent_active, branch_taken)
    active = True
    for line in t.split("\n"):
        st = line.strip()
        if st.startswith("#"):
            body = st[1:].strip()
            if body.startswith("define"):
                m = re.match(r'define\s+(\w+)', body)
                if m and active:
                    defined.add(m.group(1))
                out.append("")
                continue
            if body.startswith("undef"):
                m = re.match(r'undef\s+(\w+)', body)
                if m and active:
                    defined.discard(m.group(1))
                out.append("")
                continue
            if body.startswith("ifdef"):
                name = body[5:].strip()
                ok = name in defined and name not in LEGACY
                stack.append((active, ok))
                active = active and ok
                out.append("")
                continue
            if body.startswith("ifndef"):
                name = body[6:].strip()
                ok = name not in defined
                stack.append((active, ok))
                active = active and ok
                out.append("")
                continue
            if body.startswith("if"):
                ok = _eval_cond(body[2:], defined)
                stack.append((active, ok))
                active = active and ok
                out.append("")
                continue
            if body.startswith("elif"):
                if stack:
                    parent, taken = stack[-1]
                    ok = (not taken) and _eval_cond(body[4:], defined)
                    stack[-1] = (parent, taken or ok)
                    active = parent and ok
                out.append("")
                continue
            if body.startswith("else"):
                if stack:
                    parent, taken = stack[-1]
                    stack[-1] = (parent, True)
                    active = parent and not taken
                out.append("")
                continue
            if body.startswith("endif"):
                if stack:
                    parent, _ = stack.pop()
                    active = parent
                out.append("")
                continue
            out.append("")
            continue
        out.append(line if active else "")
    return "\n".join(out)

def norm(s):
    return " ".join(s.split())

def find_classes(txt):
    """yield (name, body, bases) for every `class [LIntExport] X [: bases] { ... }`."""
    out = []
    for m in re.finditer(r'\bclass\s+(?:LIntExport\s+)?(\w+)\s*(?::([^{;]*))?\{', txt):
        cls = m.group(1)
        bases = []
        if m.group(2):
            for b in m.group(2).split(','):
                b = re.sub(r'\b(?:public|private|protected|virtual)\b', ' ', b).strip()
                if b:
                    bases.append(b)
        i = m.end() - 1
        depth = 0
        end = -1
        for k in range(i, len(txt)):
            if txt[k] == '{': depth += 1
            elif txt[k] == '}':
                depth -= 1
                if depth == 0:
                    end = k
                    break
        if end < 0:
            continue
        body = txt[i+1:end]
        refs = []
        for rm in re.finditer(r'([\w:<>]+)\s*&\s*(m?\w+)\s*;', body):
            refs.append((rm.group(1).strip(), rm.group(2)))
        tds = set()
        for tm in re.finditer(r'typedef\s+[^;]*?\(\s*\*\s*(\w+)\s*\)', body):
            tds.add(tm.group(1))          # function pointer typedef
        for tm in re.finditer(r'typedef\s+[^;()]+?\b(\w+)\s*;', body):
            tds.add(tm.group(1))          # plain typedef
        out.append((cls, body, bases, refs, m.start(), tds))
    return out

def split_members(body):
    """split a class body into top-level `;`-terminated pieces and `{...}` blocks."""
    parts = []
    cur = []
    d = 0
    for ch in body:
        if ch == '{':
            d += 1
        elif ch == '}':
            d -= 1
            cur.append(ch)
            # an inline member body ends at its closing brace with no semicolon,
            # so cut here or the declaration that follows is swallowed
            if d == 0:
                parts.append(''.join(cur))
                cur = []
            continue
        cur.append(ch)
        if ch == ';' and d == 0:
            parts.append(''.join(cur))
            cur = []
    if ''.join(cur).strip():
        parts.append(''.join(cur))
    return parts

OPSYM = (r'->\*|->|<<=|>>=|<<|>>|<=|>=|==|!=|\+=|-=|\*=|/=|%=|&=|\|=|\^=|'
         r'&&|\|\||\+\+|--|\[\]|\(\)|[<>+\-*/%&|^!=]')

def protect_operators(s):
    """`operator->` and friends contain < > which would confuse depth counting."""
    mp = {}
    def repl(m):
        key = "OPQ%dQ" % len(mp)
        mp[key] = m.group(1)
        return "operator " + key
    return re.sub(r'operator\s*(' + OPSYM + r')', repl, s), mp

def restore_operators(s, mp):
    for k, v in mp.items():
        s = s.replace(k, v)
    return s

def match_paren(s, open_at):
    d = 0
    i = open_at
    while i < len(s):
        if s[i] == '<': d += 1
        elif s[i] == '>': d -= 1
        elif s[i] == '(' and d == 0:
            # found the parameter list
            depth = 0
            j = i
            while j < len(s):
                if s[j] == '(': depth += 1
                elif s[j] == ')':
                    depth -= 1
                    if depth == 0:
                        return i, j
                j += 1
            return -1, -1
        i += 1
    return -1, -1

def namespace_chain(txt, pos):
    """namespaces enclosing `pos`, outermost first (empty list = global)."""
    stack = []
    pat = re.compile(r'\bnamespace\s+(\w+)\s*\{|\{|\}')
    for m in pat.finditer(txt, 0, pos):
        if m.group(1):
            stack.append(m.group(1))
        elif m.group(0) == '{':
            stack.append(None)
        elif stack:
            stack.pop()
    return [x for x in stack if x]

def defined_elsewhere():
    """methods already defined inline in another header: the compiler emits those
    bodies itself, so a second definition here would be C2084."""
    found = set()
    for fn in os.listdir(CPP_DIR):
        if not fn.endswith(".h"):
            continue
        raw = io.open(os.path.join(CPP_DIR, fn), encoding="utf-8", errors="replace").read()
        raw = re.sub(r'/\*.*?\*/', ' ', raw, flags=re.S)
        raw = re.sub(r'//[^\n]*', ' ', raw)
        for m in re.finditer(r'\b(H\w+)::(~?\w+)\s*\([^;{]*\)[^;{]*\{', raw):
            found.add((m.group(1), m.group(2)))
    return found

PREFIX = re.compile(r'^(?:(?:public|private|protected)\s*:|static|virtual|inline|explicit|LIntExport|HLIBAPI|HUserExport)\s+')

def parse_method(decl, cls):
    s = norm(decl).rstrip(';').strip()
    if not s or '(' not in s:
        return None
    s, opmap = protect_operators(s)
    # `void inline Serialize(...)` -- the modifier can sit after the return type
    s = re.sub(r'\b(?:inline|virtual|static|explicit)\b', ' ', s)
    s = norm(s)
    # drop leading access specifiers and modifiers repeatedly
    changed = True
    while changed:
        changed = False
        m = PREFIX.match(s)
        if m:
            s = s[m.end():].strip(); changed = True
    if not s:
        return None
    op, cp = match_paren(s, 0)
    if op < 0:
        return None
    head = s[:op].strip()
    params = s[op+1:cp].strip()
    tail = norm(s[cp+1:]).strip()
    if not head:
        return None
    # a data member with an initializer like `int x = f(1)` is not a method
    if '=' in head and 'operator' not in head:
        return None
    if 'operator' in head:
        idx = head.find('operator')
        name = head[idx:].strip()
        ret = head[:idx].strip()
    else:
        m = re.search(r'([~\w]+)$', head)
        if not m:
            return None
        name = m.group(1)
        ret = head[:m.start()].strip()
    # a method name must look like an identifier or an operator
    if not re.match(r'^(?:[~\w]+|operator\b.*)$', name):
        return None
    name = restore_operators(name, opmap)
    # `operator =` and `operator=` must normalise to the same key
    name = re.sub(r'operator\s+([^\w\s])', r'operator\1', name)
    return {"ret": restore_operators(ret, opmap),
            "name": name,
            "params": restore_operators(params, opmap),
            "tail": restore_operators(tail, opmap)}

# Classes with no default constructor: `T()` would not compile for them.
# Only the classes that really cannot be default constructed. This list used to
# include HObject / HObjectBase / HDataBase / HHandleBase / HHandle, which DO
# have a default constructor -- that mistake made the generator emit
# `return *(HObject*)0;`, i.e. dereference a null pointer, in 51 bodies.
NO_DEFAULT_CTOR = {"HObjectVector", "HTupleVector", "HVector", "HException",
                   "HTupleElement"}

# The vector classes have no default constructor but accept a dimension; a leaf
# vector of dimension 0 is their empty value.
VECTOR_WITH_DIM_CTOR = {"HObjectVector", "HTupleVector", "HVector"}

# Base classes that cannot be default constructed but do have a constructor the
# placeholder can call with a failure code.
BASE_CTOR_ARGS = {"HException": '"" , H_MSG_FAIL'}

INT_WORDS = {
    "int", "long", "short", "char", "bool", "size_t", "unsigned", "signed",
    "Hlong", "Herror", "Hkey", "INT4_8", "INT4", "INT8", "int64_t", "uint64_t",
    "int32_t", "uint32_t", "UINT4_8", "HparType", "HcparType", "Hfeature",
}
FLOAT_WORDS = {"double", "float"}

def split_params(params):
    """top level comma split, dropping default arguments."""
    if not params.strip() or params.strip() == "void":
        return []
    out = []
    cur = []
    d = 0
    for ch in params:
        if ch in "(<[":
            d += 1
        elif ch in ")>]":
            d -= 1
        cur.append(ch)
        if ch == ',' and d == 0:
            out.append(''.join(cur)[:-1])
            cur = []
    if ''.join(cur).strip():
        out.append(''.join(cur))
    res = []
    for a in out:
        a = a.strip()
        # drop `= default`
        eq = 0
        depth = 0
        cut = -1
        prev = ''
        for i, ch in enumerate(a):
            if ch in "(<[":
                depth += 1
            elif ch in ")>]":
                depth -= 1
            elif ch == '=' and depth == 0 and prev not in '=!<>' and (i + 1 >= len(a) or a[i+1] != '='):
                cut = i
                break
            prev = ch
        if cut > 0:
            a = a[:cut].strip()
        res.append(a)
    return res

def clean_tail(tail):
    t = re.sub(r'\b(?:override|final)\b', ' ', tail)
    return norm(t).strip()

def strip_cv(t):
    t = norm(t)
    while t.startswith("const "):
        t = t[len("const "):].strip()
    return t

def safe_ref_body(type_name):
    """Body for a reference return of `type_name`.
    Never dereferences a null pointer: a class that has a default constructor
    gets a function-local static, a vector class gets a leaf vector, and a
    class with no safe empty value throws instead of returning garbage."""
    base = type_name.split("::")[-1].strip()
    if base in VECTOR_WITH_DIM_CTOR:
        return "{ static %s s(0); return s; }" % type_name
    if base in NO_DEFAULT_CTOR:
        return '{ throw HalconCpp::HException("", H_MSG_FAIL); }'
    return "{ static %s s; return s; }" % type_name


def ctor_arg(type_name):
    """Argument for a base class or reference member initialiser.
    `Base(*(Base*)0)` read through a null pointer; a default constructed base is
    what a placeholder wants, and a vector class takes a dimension."""
    base = type_name.split("::")[-1].strip()
    if base in VECTOR_WITH_DIM_CTOR:
        return "0"
    if base in BASE_CTOR_ARGS:
        return BASE_CTOR_ARGS[base]
    return ""


def dummy_ref(type_name):
    """Expression binding a reference member to an empty object."""
    base = type_name.split("::")[-1].strip()
    if base in VECTOR_WITH_DIM_CTOR:
        return "hcppDummyRefDim<%s>()" % type_name
    return "hcppDummyRef<%s>()" % type_name


def make_body(pr, cls, bases=None, refs=None):
    ret = pr["ret"].strip()
    name = pr["name"].strip()
    if name.startswith("~"):
        return "{}"
    if name == cls:
        inits = ["%s(%s)" % (b, ctor_arg(b)) for b in (bases or [])]
        for rt, rn in (refs or []):
            inits.append("%s(%s)" % (rn, dummy_ref(rt)))
        if inits:
            return ": %s {}" % ", ".join(inits)
        return "{}"
    if ret == "":
        # conversion operator: the return type is what follows 'operator'
        conv = name[len("operator"):].strip()
        conv_clean = strip_cv(conv)
        if '*' in conv_clean:
            return "{ return 0; }"
        if conv_clean.split("::")[-1].strip() in NO_DEFAULT_CTOR:
            return safe_ref_body(conv_clean)
        return "{ return %s(); }" % conv_clean
    r = strip_cv(ret)
    if r == "void":
        return "{}"
    if '*' in r:
        return "{ return 0; }"
    if '&' in r:
        bare = r.replace('&', ' ').strip()
        if bare == cls:
            return "{ return *this; }"
        return safe_ref_body(bare)
    if r in ("bool",):
        return "{ return false; }"
    if r in FLOAT_WORDS:
        return "{ return 0.0; }"
    if r in INT_WORDS or re.match(r'^u?int\d+_t$', r):
        # Herror is an error code: answering 0 means H_MSG_OK and lied about
        # 2672 bodies whose output parameters were never written. A failure code
        # is the honest answer for a placeholder.
        if r == "Herror":
            return "{ return H_MSG_FAIL; }"
        return "{ return 0; }"
    base = r.split("::")[-1].strip()
    if base in VECTOR_WITH_DIM_CTOR:
        return "{ return %s(0); }" % r
    if base in NO_DEFAULT_CTOR:
        return '{ throw HalconCpp::HException("", H_MSG_FAIL); }'
    return "{ return %s(); }" % r

# Symbols that source/interfaces/CPP/runtime/{cpp_types,cpp_api}.cpp implement
# for real. Each entry is (class, method name, number of parameters); anything
# listed here must not get a placeholder body or the link would see two
# definitions. Keep this in sync with those two files.
def param_types(params):
    """`Hproc_handle proc, int par, const HTuple& t` -> `Hproc_handle,int,const HTuple&`
    so a handwritten symbol can be named precisely enough to tell overloads
    apart."""
    out = []
    for a in split_params(params):
        a = " ".join(a.split())
        # strip a trailing identifier (the parameter name), keep the type
        m = re.match(r'^(.*?)(?:\s+([A-Za-z_]\w*))$', a)
        if m and not a.endswith("&") and not a.endswith("*"):
            a = m.group(1).strip()
        out.append(a)
    return ",".join(out)

HANDWRITTEN = {
    # ---- tuple arithmetic (runtime/cpp_ops.cpp)
    (None, "CountSeconds", "HTuple*"),
    (None, "operator+", "const HTuple&,const HTuple&"),
    (None, "operator-", "const HTuple&,const HTuple&"),
    (None, "operator*", "const HTuple&,const HTuple&"),
    (None, "operator/", "const HTuple&,const HTuple&"),
    # ---- HalconAPI (runtime/cpp_api.cpp)
    ("HTuple", "HTuple", "const Hctuple&,bool"),
    # ---- image construction from raw pointers (runtime/cpp_ops.cpp)
    (None, "GenImage1", "HObject*,const HTuple&,const HTuple&,const HTuple&,const HTuple&"),
    (None, "GenImage3", "HObject*,const HTuple&,const HTuple&,const HTuple&,const HTuple&,const HTuple&,const HTuple&"),
    # ---- HDict (runtime/cpp_ops.cpp): the generated stub left the handle 0
    ("HDict", "CreateDict", ""),
    # ---- handle tuples (runtime/cpp_types.cpp): the generated stub left the
    #      tuple empty, so every HDevEngine call that passed a dict handle as a
    #      control parameter crashed the caller on first element access
    ("HTuple", "HTuple", "const HHandle&"),
    ("HTuple", "HTuple", "const HTupleElement&"),
    ("HalconAPI", "PreCall", "int"),
    ("HalconAPI", "CallProcedure", "Hproc_handle"),
    ("HalconAPI", "PostCall", "Hproc_handle,Herror"),
    ("HalconAPI", "InitOutp", "Hproc_handle,int"),
    ("HalconAPI", "Store", "Hproc_handle,int,const HObjectBase&"),
    ("HalconAPI", "Store", "Hproc_handle,int,Hkey"),
    ("HalconAPI", "Store", "Hproc_handle,int,const HTuple&"),
    ("HalconAPI", "Store", "Hproc_handle,int,Hlong"),
    ("HalconAPI", "Store", "Hproc_handle,int,double"),
    ("HalconAPI", "StoreEnc", "Hproc_handle,int,const HTuple&"),
    ("HalconAPI", "Load", "Hproc_handle,int,HObjectBase*"),
    ("HalconAPI", "Load", "Hproc_handle,int,Hkey*"),
    ("HalconAPI", "Load", "Hproc_handle,int,HTuple*"),
    ("HalconAPI", "LoadEnc", "Hproc_handle,int,HTuple*"),
    ("HalconAPI", "Store", "Hproc_handle,int,const char*"),
    ("HalconAPI", "Store", "Hproc_handle,int,const HString&"),
    ("HalconAPI", "Store", "Hproc_handle,int,const wchar_t*"),
    ("HalconAPI", "StoreEnc", "Hproc_handle,int,const char*"),
    ("HalconAPI", "StoreEnc", "Hproc_handle,int,const HString&"),
    ("HalconAPI", "Load", "Hproc_handle,int,Hlong*"),
    ("HalconAPI", "Load", "Hproc_handle,int,double*"),
    ("HalconAPI", "LoadEnc", "Hproc_handle,int,HString*"),
    ("HObjectBase", "Detach", ""),
    ("HObjectBase", "IsInitialized", ""),
    ("HalconAPI", "CopyObject", "Hkey"),
    ("HalconAPI", "ClearObject", "Hkey"),
    # ---- HObjectBase
    ("HObjectBase", "HObjectBase", ""),
    ("HObjectBase", "HObjectBase", "Hkey,bool"),
    ("HObjectBase", "HObjectBase", "const HObjectBase&"),
    ("HObjectBase", "~HObjectBase", ""),
    ("HObjectBase", "operator=", "const HObjectBase&"),
    ("HObjectBase", "SetKey", "Hkey,bool"),
    ("HObjectBase", "Key", ""),
    ("HObjectBase", "CopyKey", ""),
    ("HObjectBase", "Clear", ""),
    ("HObjectBase", "operator==", "const HObjectBase&"),
    ("HObjectBase", "operator!=", "const HObjectBase&"),
    # ---- HException / HOperatorException
    ("HException", "InitException", "const HString&,const HString&,Herror,const HTuple&"),
    ("HException", "HException", "const char*,Herror"),
    ("HException", "HException", "const char*,const char*,Herror"),
    ("HException", "HException", "const HException&"),
    ("HException", "~HException", ""),
    ("HException", "operator=", "const HException&"),
    ("HOperatorException", "Throw", "const char*,Herror"),
    ("HOperatorException", "Throw", "int,Herror"),
    ("HOperatorException", "Throw", "Hproc_handle,Herror"),
    ("HOperatorException", "HOperatorException", "Hproc_handle,Herror"),
    ("HOperatorException", "HOperatorException", "int,Herror"),
    ("HOperatorException", "HOperatorException", "const char*,Herror"),
    ("HOperatorException", "HOperatorException", "const HOperatorException&"),
    # ---- HTuple (core data model only)
    ("HTuple", "HTuple", ""),
    ("HTuple", "HTuple", "Hlong"),
    ("HTuple", "HTuple", "int"),
    ("HTuple", "HTuple", "double"),
    ("HTuple", "HTuple", "float"),
    ("HTuple", "HTuple", "const char*"),
    ("HTuple", "HTuple", "const wchar_t*"),
    ("HTuple", "HTuple", "const HString&"),
    ("HTuple", "HTuple", "const HTuple&"),
    ("HTuple", "HTuple", "HTupleData*"),
    ("HTuple", "~HTuple", ""),
    ("HTuple", "operator=", "const HTuple&"),
    ("HTuple", "GetHctupleRef", ""),
    ("HTuple", "GetHctuple", "Hctuple&,bool"),
    ("HTuple", "Clear", ""),
    ("HTuple", "InitFromTupleData", "HTupleData*"),
    ("HTuple", "MoveFromHctuple", "Hctuple&"),
    # ---- implemented operator forwarders (runtime/cpp_ops.cpp)
    ("HImage", "ReadImage", "const HTuple&"),
    ("HRegion", "GenRectangle1", "const HTuple&,const HTuple&,const HTuple&,const HTuple&"),
    ("HRegion", "GenRectangle1", "double,double,double,double"),
    ("HRegion", "AreaCenter", "HTuple*,HTuple*"),
    # ---- operator forwarding bodies (runtime/cpp_ops.cpp). Every parameter
    # class is covered so the index rule stays exercised: output object only
    # (ReadImage), output object + input controls (GenRectangle1), input object
    # + output controls (AreaCenter), input object + output object
    # (Connection/Threshold), four input controls with one string
    # (SelectShape), no object at all with a string result (GetErrorText),
    # input object + one numeric output (CountObj).
    ("HImage", "GenImageConst", "const HString&,Hlong,Hlong"),
    ("HImage", "Threshold", "const HTuple&,const HTuple&"),
    ("HImage", "Threshold", "double,double"),
    ("HRegion", "Connection", ""),
    ("HRegion", "SelectShape", "const HTuple&,const HString&,const HTuple&,const HTuple&"),
    ("HObject", "CountObj", ""),
    ("HSystem", "GetErrorText", "Hlong"),
    # ---- second batch: one body per remaining parameter class
    ("HImage", "GetImageSize", "HTuple*,HTuple*"),
    ("HObject", "GenEmptyObj", ""),
    ("HRegion", "GetRegionRuns", "HTuple*,HTuple*,HTuple*"),
    ("HRegion", "GenRegionRuns", "const HTuple&,const HTuple&,const HTuple&"),
    ("HObject", "CopyObj", "Hlong,Hlong"),
    ("HObject", "ConcatObj", "const HObject&"),
    ("HImage", "GetGrayval", "const HTuple&,const HTuple&"),
    ("HImage", "SetGrayval", "const HTuple&,const HTuple&,const HTuple&"),
    ("HSystem", "CountSeconds", ""),
    ("HMisc", "DistancePp", "const HTuple&,const HTuple&,const HTuple&,const HTuple&"),
    ("HMisc", "AngleLx", "const HTuple&,const HTuple&,const HTuple&,const HTuple&"),
    ("HRegion", "CopyObj", "Hlong,Hlong"),
    ("HImage", "CopyObj", "Hlong,Hlong"),
    ("HRegion", "ConcatObj", "const HRegion&"),
    ("HImage", "ConcatObj", "const HImage&"),
    # ---- HSmartPtrRef (runtime/cpp_element.cpp; declared in HSmartPtr.h,
    #      i.e. outside namespace HalconCpp)
    ("HSmartPtrRef", "HSmartPtrRef", ""),
    ("HSmartPtrRef", "addref", ""),
    ("HSmartPtrRef", "deref", ""),
    # ---- HTupleElement + HTuple element access (runtime/cpp_element.cpp)
    ("HTupleElement", "HTupleElement", "HTuple*,Hlong"),
    ("HTupleElement", "HTupleElement", "HTuple*,Hlong index[],Hlong"),
    ("HTupleElement", "HTupleElement", "const HTuple*,Hlong"),
    ("HTupleElement", "HTupleElement", "const HTuple*,Hlong index[],Hlong"),
    ("HTupleElement", "HTupleElement", "const HTupleElement&"),
    ("HTupleElement", "HTupleElement", "const HTuple&"),
    ("HTupleElement", "HTupleElement", "Hlong"),
    ("HTupleElement", "HTupleElement", "int"),
    ("HTupleElement", "HTupleElement", "double"),
    ("HTupleElement", "HTupleElement", "const HHandle&"),
    ("HTupleElement", "HTupleElement", "const HString&"),
    ("HTupleElement", "HTupleElement", "const char*"),
    ("HTupleElement", "HTupleElement", "const wchar_t*"),
    ("HTupleElement", "~HTupleElement", ""),
    ("HTupleElement", "operator=", "const HTupleElement&"),
    ("HTupleElement", "Type", ""),
    ("HTupleElement", "Type", "Hlong"),
    ("HTupleElement", "ParentLength", ""),
    ("HTupleElement", "IndexInBounds", ""),
    ("HTupleElement", "Index", ""),
    ("HTupleElement", "Length", ""),
    ("HTupleElement", "I", ""),
    ("HTupleElement", "L", "Hlong"),
    ("HTupleElement", "L", ""),
    ("HTupleElement", "D", "Hlong"),
    ("HTupleElement", "D", ""),
    ("HTupleElement", "S", "Hlong"),
    ("HTupleElement", "S", ""),
    ("HTupleElement", "H", "Hlong"),
    ("HTupleElement", "H", ""),
    ("HTupleElement", "C", "Hlong"),
    ("HTupleElement", "C", ""),
    ("HTupleElement", "ToTuple", ""),
    ("HTupleElement", "CreateElement", "Hlong index[],Hlong"),
    ("HTuple", "operator[]", "Hlong"),
    ("HTuple", "operator[]", "const HTuple&"),
    ("HTuple", "Length", ""),
    ("HTuple", "Type", ""),
    # ---- HString (core data model only)
    ("HString", "HString", ""),
    ("HString", "HString", "const char*"),
    ("HString", "HString", "const wchar_t*"),
    ("HString", "HString", "const HString&"),
    ("HString", "HString", "const HStringData&"),
    ("HString", "~HString", ""),
    ("HString", "operator=", "const HString&"),
    ("HString", "TextA", ""),
    ("HString", "TextW", ""),
    ("HString", "LengthA", ""),
    ("HString", "LengthW", ""),
    ("HString", "IsEmpty", ""),
    ("HString", "ToUtf8", ""),
    # ---- HTuple text rendering (runtime/cpp_types.cpp)
    ("HTuple", "ToString", ""),
    ("HTuple", "TupleString", "const HTuple&"),
}

def collect():
    entries = []
    skipped_tmpl = 0
    other_defs = defined_elsewhere()
    for fn in sorted(os.listdir(CPP_DIR)):
        if not fn.endswith(".h"):
            continue
        raw = io.open(os.path.join(CPP_DIR, fn), encoding="utf-8", errors="replace").read()
        txt = strip_comments_and_preproc(raw)
        for cls, cbody, bases, refs, cpos, tds in find_classes(txt):
            if cls in ("HSmartPtr", "HTupleElementData"):
                skipped_tmpl += 1
                continue
            for piece in split_members(cbody):
                p = piece.strip()
                if not p or '{' in p or '(' not in p:
                    continue
                if p.startswith("typedef") or p.startswith("using "):
                    continue
                r = parse_method(p, cls)
                if r is None:
                    continue
                if re.search(r'=\s*0\s*$', r["tail"]):
                    continue
                if re.search(r'=\s*(?:default|delete)\s*$', r["tail"]):
                    continue
                if (cls, r["name"]) in other_defs:
                    continue
                if (cls, r["name"], param_types(r["params"])) in HANDWRITTEN:
                    continue
                rt = r["ret"].strip()
                nm = r["name"].strip()
                is_ctor = (nm == cls) or nm.startswith('~')
                if not is_ctor and rt == "" and "operator" not in nm:
                    continue
                entries.append({
                    "cls": cls,
                    "ret": rt,
                    "name": nm,
                    "params": ", ".join(split_params(r["params"])),
                    "tail": clean_tail(r["tail"]),
                    "is_ctor": is_ctor,
                    "bases": bases,
                    "refs": refs,
                    "ns": "::".join(namespace_chain(txt, cpos)),
                    "typedefs": tds,
                })
    return entries, skipped_tmpl

def collect_free_functions():
    """namespace level `LIntExport void Threshold(...)` declarations, i.e. the
    procedural HalconCpp::OperatorName(...) API in HOperatorSet.h."""
    out = []
    for fn in sorted(os.listdir(CPP_DIR)):
        if not fn.endswith(".h"):
            continue
        raw = io.open(os.path.join(CPP_DIR, fn), encoding="utf-8", errors="replace").read()
        txt = strip_comments_and_preproc(raw)
        # blank out the class bodies so only namespace scope declarations remain
        chars = list(txt)
        for m in re.finditer(r'\bclass\s+(?:LIntExport\s+)?(\w+)\s*(?::[^{;]*)?\{', txt):
            i = m.end() - 1
            depth = 0
            for k in range(i, len(txt)):
                if txt[k] == '{':
                    depth += 1
                elif txt[k] == '}':
                    depth -= 1
                    if depth == 0:
                        for j in range(i, k + 1):
                            if chars[j] != '\n':
                                chars[j] = ' '
                        break
        scope = ''.join(chars)
        pos = 0
        while True:
            at = scope.find("LIntExport", pos)
            if at < 0:
                break
            pos = at + len("LIntExport")
            open_at = scope.find("(", pos)
            if open_at < 0:
                break
            seg = scope[pos:open_at]
            if any(c in seg for c in ";{}"):
                continue
            close_at = scope.find(")", open_at)
            if close_at < 0:
                break
            params = scope[open_at + 1:close_at]
            after = scope[close_at + 1:close_at + 40]
            if not after.lstrip().startswith(";"):
                continue
            seg = " ".join(seg.split())
            # `operator` must be a standalone token: query_operator_info has it
            # in the middle of the identifier
            idx = -1
            for om in re.finditer(r'(?<![\w])operator(?![\w])', seg):
                idx = om.start()
            if idx <= 0:
                idx = -1
            if idx >= 0:
                ret = seg[:idx].strip()
                name = seg[idx:].strip()
            else:
                bits = seg.rsplit(" ", 1)
                if len(bits) != 2:
                    continue
                ret, name = bits[0].strip(), bits[1].strip()
            if not ret or not name:
                continue
            ret = re.sub(r'\b(?:inline|static|virtual|explicit)\b', ' ', ret).strip()
            if not ret:
                continue
            ns = "::".join(namespace_chain(scope, at))
            if (None, name, param_types(params)) in HANDWRITTEN:
                pos = close_at
                continue
            out.append({
                "ret": ret,
                "name": name,
                "params": ", ".join(split_params(params)),
                "tail": "",
                "cls": None,
                "is_ctor": False,
                "bases": [],
                "refs": [],
                "ns": ns,
            })
            pos = close_at
    return out

# ---- operator overloads that the headers declare through macros -----------

MACRO_RE = re.compile(
    r'#\s*define\s+(H_\w*OP\w*OVERLOAD_DECLARATION)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)')
NESTED_RE = re.compile(r'H_\w*OVERLOAD_DECLARATION\s*\(')

def _logical_body(lines, i):
    body = [lines[i]]
    while body[-1].rstrip().endswith(chr(92)):
        i += 1
        if i >= len(lines):
            break
        body.append(lines[i])
    text = "\n".join(body)
    return text.replace(chr(92) + "\n", " "), i

def _decl_to_def(chunk, opname, qualify):
    """`[LIntExport] RET [&] operator <opname>(args)` -> a definition."""
    chunk = " ".join(chunk.split())
    keep_export = chunk.startswith("LIntExport")
    core = chunk[len("LIntExport"):].strip() if keep_export else chunk
    key = "operator " + opname
    if key not in core:
        return None
    open_at = core.find(key)
    par_open = core.find("(", open_at)
    par_close = core.rfind(")")
    if par_open < 0 or par_close < par_open:
        return None
    head = core[:par_open].strip()
    args = " ".join(core[par_open + 1:par_close].split())
    op_idx = head.find("operator")
    ret_part = head[:op_idx].strip() if op_idx >= 0 else head.strip()
    words = ret_part.split()
    ret = words[-1] if words else ""
    if ret.endswith("&"):
        body = "return *this;"
    elif ret == "bool":
        body = "return false;"
    elif "*" in ret:
        body = "return 0;"
    else:
        body = "return %s();" % ret
    # A tuple arithmetic operator with one scalar operand is the same operator
    # with the scalar promoted to a one element tuple, which is what HDevelop
    # code writes as `(T2 - T1) * 1000.0`. Without this the overload answered an
    # empty tuple while its tuple/tuple sibling answered the real result.
    SCALARS = ("int", "Hlong", "float", "double")
    if ret == "RET" and opname == "OP":
        par = [q.strip() for q in args.split(",")]
        if len(par) == 2 and par[0].split() and par[1].split():
            t0 = " ".join(par[0].split()[:-1])
            t1 = " ".join(par[1].split()[:-1])
            n0 = par[0].split()[-1]
            n1 = par[1].split()[-1]
            if t0 == "const HTuple&" and t1 in SCALARS:
                body = "return %s %s HTuple(%s);" % (n0, opname, n1)
            elif t1 == "const HTuple&" and t0 in SCALARS:
                body = "return HTuple(%s) %s %s;" % (n0, opname, n1)
    if qualify:
        idx = head.rfind("operator")
        if idx > 0:
            head = head[:idx] + "RET::" + head[idx:]
    prefix = "LIntExport " if keep_export else ""
    return "%s%s(%s) { %s }" % (prefix, head, args, body)

def operator_macro_defs():
    """Rewrite every operator-declaring macro so it emits definitions, then let
    the call sites be replayed. The parameter names differ between the plain
    (`OP`) and compound (`OP_COMPOUND`) families, so each macro carries its own."""
    found = {}
    for fn in sorted(os.listdir(CPP_DIR)):
        if not fn.endswith(".h"):
            continue
        lines = io.open(os.path.join(CPP_DIR, fn), encoding="utf-8",
                        errors="replace").read().split("\n")
        i = 0
        while i < len(lines):
            m = MACRO_RE.match(lines[i].strip())
            if m:
                name, p1, p2 = m.group(1), m.group(2), m.group(3)
                text, i = _logical_body(lines, i)
                body = text[text.index("("):]
                body = body[body.index(")") + 1:].strip()
                if body and name not in found:
                    found[name] = (p2, body)
            i += 1

    result = []
    for name, (opname, body) in found.items():
        pieces = []
        for chunk in body.split(";"):
            chunk = chunk.strip()
            if not chunk:
                continue
            nested = re.findall(r'(H_\w*OVERLOAD_DECLARATION\s*\([^)]*\))', chunk)
            for call in nested:
                pieces.append(call)
                chunk = chunk.replace(call, " ")
            chunk = chunk.strip()
            if not chunk:
                continue
            d = _decl_to_def(chunk, opname, qualify=name.startswith("H_COMPOUND"))
            if d:
                pieces.append(d)
        result.append((name, opname, pieces))

    calls = []
    for fn in sorted(os.listdir(CPP_DIR)):
        if not fn.endswith(".h"):
            continue
        text = io.open(os.path.join(CPP_DIR, fn), encoding="utf-8",
                       errors="replace").read()
        # commented out call sites must not be replayed
        text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
        text = re.sub(r'//[^\n]*', ' ', text)
        for key in ("H_BIN_OP_OVERLOAD_DECLARATION",
                    "H_COMPOUND_OP_OVERLOAD_DECLARATION"):
            pos = 0
            while True:
                at = text.find(key + "(", pos)
                if at < 0:
                    break
                pos = at + len(key)
                open_at = text.find("(", at)
                close_at = text.find(")", open_at)
                if open_at < 0 or close_at < 0:
                    break
                parts = [x.strip() for x in text[open_at + 1:close_at].split(",")]
                if len(parts) == 2 and parts[0] and parts[1] and parts[0] != "RET":
                    entry = (key, parts[0], parts[1])
                    if entry not in calls:
                        calls.append(entry)
                pos = close_at
    return result, calls


IMPLEMENTED = os.path.join("source", "interfaces", "CPP", "runtime", "implemented.txt")


def load_implemented():
    """Symbols whose bodies live in source/interfaces/CPP/runtime/*.cpp.

    One entry per line, '#' starts a comment.  A bare class name skips every
    member of that class; 'Class::method' skips that one function.  Same idea as
    source/interfaces/C/implemented.txt on the C side, so a hand written body
    and its generated placeholder can never both define a symbol.
    """
    names = set()
    if not os.path.exists(IMPLEMENTED):
        return names
    for line in io.open(IMPLEMENTED, encoding="utf-8"):
        s = line.split("#")[0].strip()
        if not s:
            continue
        names.add(s)
    return names


def main():
    entries, skipped_tmpl = collect()
    free = collect_free_functions()
    entries = entries + free
    out = []
    out.append("/* Auto-generated by tools/gen_halconcpp_stubs.py -- do not edit.")
    out.append(" *")
    out.append(" * One placeholder body per out-of-line method declared in")
    out.append(" * include/halconcpp/*.h. Compiling these against the shipped headers")
    out.append(" * makes the compiler emit the exact decorated names that")
    out.append(" * baseline/halconcpp.exports.txt records, so halconcpp.dll exports the")
    out.append(" * same 14098 symbols as the released build from day one.")
    out.append(" *")
    out.append(" *")
    out.append(" * WARNING: every body here is a placeholder. These definitions exist")
    out.append(" * only so the compiler emits the exported decorated names; they do NOT")
    out.append(" * implement the C++ binding. An Herror method answers H_MSG_FAIL,")
    out.append(" * NOT 0 (which is H_MSG_OK and would claim success while leaving")
    out.append(" * every output parameter untouched); a reference return answers an")
    out.append(" * empty static object or throws, and no body dereferences a null")
    out.append(" * pointer.")
    out.append(" *")
    out.append(" * Making the C++ layer actually work needs, in this order:")
    out.append(" *   C1  implement HTupleData / HStringData (layouts recovered, see")
    out.append(" *       docs/HANDOVER.md section 2 \"C1 ...\")")
    out.append(" *   C2  implement HTuple / HTupleElement / HString members")
    out.append(" *   C3  implement HalconAPI (12 functions, spec in the same section)")
    out.append(" *   C4  teach this generator to emit the real 5 step forwarding body")
    out.append(" *       (PreCall(opid) / Store.. / InitOutp / CallProcedure /")
    out.append(" *        Load / PostCall) instead of an empty body")
    out.append(" *")
    out.append(" * Regenerate with:  python tools/gen_halconcpp_stubs.py")
    out.append(" */")
    out.append("")
    out.append("// The released build enables the legacy procedural API, which is why")
    out.append("// its exports include abs_diff_image and friends.")
    # keep the macro environment identical to the one the generator parsed with
    out.append("#define HCPP_LEGACY_API 1")
    out.append("#define HCPP_LEGACY_HANDLE_API 1")
    out.append("#define _NATIVE_WCHAR_T_DEFINED 1")
    out.append("")
    out.append('#include "halconcpp/HalconCpp.h"')
    out.append("")
    out.append("// Headers that HalconCpp.h does not pull in but the declarations below")
    out.append("// live in. HSmartPtr / HTupleElement are templates and get no stubs.")
    out.append('#include "halconcpp/HDevThread.h"')
    out.append('#include "halconcpp/HalconAPI.h"')
    out.append("")
    out.append("// Empty objects for the reference members a placeholder constructor has")
    out.append("// to bind. They never touch a null pointer, unlike the `*(T*)0` the")
    out.append("// earlier generator emitted.")
    out.append("template <typename T> static T& hcppDummyRef()")
    out.append("{")
    out.append("  static T s;")
    out.append("  return s;")
    out.append("}")
    out.append("template <typename T> static T& hcppDummyRefDim()")
    out.append("{")
    out.append("  static T s(0);")
    out.append("  return s;")
    out.append("}")
    out.append("")
    out.append("// The headers declare the HTuple operator overloads through macros that")
    out.append("// expand to ~35 declarations each. The macros are redefined here with")
    out.append("// bodies and the call sites are replayed, which is the only way to")
    out.append("// export every overload. The in-class compound assignment macros need a")
    out.append("// RET:: qualifier because their definitions live outside the class.")
    macro_defs, macro_calls = operator_macro_defs()
    for name, opname, pieces in macro_defs:
        out.append("#undef %s" % name)
        out.append("#define %s(RET, %s) " % (name, opname) + chr(92))
        for k, piece in enumerate(pieces):
            last = (k == len(pieces) - 1)
            out.append("  " + piece + ("" if last else " " + chr(92)))
        out.append("")
    out.append("")
    out.append("#if defined(_MSC_VER)")
    out.append("#  pragma warning(disable : 4100) /* unreferenced formal parameter */")
    out.append("#  pragma warning(disable : 4189) /* local variable initialized but not referenced */")
    out.append("#  pragma warning(disable : 4701) /* potentially uninitialized local */")
    out.append("#  pragma warning(disable : 4180) /* qualifier applied to function type */")
    out.append("#endif")
    out.append("")
    skip_names = load_implemented()
    skipped_implemented = 0
    cur = None
    cur_ns = "__start__"
    for e in entries:
        # A bare name in implemented.txt covers a whole class or a free
        # function; "Class::method" covers one member.
        if e["cls"] is not None and e["cls"] in skip_names:
            skipped_implemented += 1
            continue
        if e["cls"] is not None and ("%s::%s" % (e["cls"], e["name"])) in skip_names:
            skipped_implemented += 1
            continue
        if e["cls"] is None and e["name"] in skip_names:
            skipped_implemented += 1
            continue
        if e["ns"] != cur_ns:
            if cur_ns and cur_ns != "__start__":
                out.append("}")
                out.append("")
            if e["ns"]:
                out.append("namespace %s" % e["ns"])
                out.append("{")
            cur_ns = e["ns"]
            cur = None
        if e["cls"] != cur:
            out.append("")
            out.append("// ---- %s" % (e["cls"] or "free functions"))
            cur = e["cls"]
        if e["cls"] is None:
            sig = "%s %s(%s)" % (e["ret"], e["name"], e["params"])
        elif e["is_ctor"]:
            sig = "%s::%s(%s)" % (e["cls"], e["name"], e["params"])
        else:
            ret = e["ret"]
            if ret in e.get("typedefs", ()):
                # a nested typedef is not visible unqualified outside the class
                ret = "%s::%s" % (e["cls"], ret)
            sig = "%s %s::%s(%s)" % (ret, e["cls"], e["name"], e["params"])
        if e["tail"]:
            sig += " " + e["tail"]
        out.append(sig + " " + make_body(e, e["cls"], e.get("bases"), e.get("refs")))
    if cur_ns != "__start__" and cur_ns:
        out.append("}")
    # static data members need an out-of-class definition before the linker can
    # resolve them; the declarations come straight from the headers
    out.append("")
    out.append("// ---- static data members (declarations in the headers, definitions here)")
    out.append("// HObjectBase.h:26   static const Hkey UNDEF;")
    out.append("// HHandleBase.h:141  static const Hphandle HANDLE_INVALID;")
    out.append("// HException.h:106   static Handler handler;")
    out.append("// HHandleBase.h      extern const LIntExport HHandle HNULL;")
    out.append("namespace HalconCpp")
    out.append("{")
    # HObjectBase::UNDEF lives in runtime/cpp_api.cpp
    if "HHandleBase" not in skip_names:
        out.append("const Hphandle HHandleBase::HANDLE_INVALID = 0;")
    out.append("HException::Handler HException::handler = 0;")
    out.append("const HHandle HNULL = HHandle(0);")
    out.append("}")
    out.append("")
    if macro_calls:
        out.append("")
        out.append("namespace HalconCpp")
        out.append("{")
        out.append("// replay the call sites so the redefined macros emit definitions")
        for key, ret, op in macro_calls:
            out.append("%s(%s, %s)" % (key, ret, op))
        out.append("}")
    print("  operator macro calls:", len(macro_calls))

    out.append("")
    dst = os.path.join("source", "interfaces", "CPP", "generated", "stubs.cpp")
    io.open(dst, "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
    print("wrote", dst)
    print("  methods:", len(entries) - len(free), " free functions:", len(free),
          " template classes skipped:", skipped_tmpl)
    print("  hand written symbols skipped:", skipped_implemented)

main()
