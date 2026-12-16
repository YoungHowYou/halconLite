#include <windows.h>
#include <dwrite.h>

#include <vector>

extern "C" bool HtsDWriteEnumerateFonts(
    bool (*add)(void* context, wchar_t const* name, unsigned int length),
    void* context)
{
  using CreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
  HMODULE module = LoadLibraryW(L"dwrite.dll");
  IDWriteFactory* factory = nullptr;
  IDWriteFontCollection* collection = nullptr;
  bool ok = false;

  if (module == nullptr)
    return false;
  auto create = reinterpret_cast<CreateFactory>(GetProcAddress(module, "DWriteCreateFactory"));
  if (create == nullptr ||
      FAILED(create(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                    reinterpret_cast<IUnknown**>(&factory))) ||
      FAILED(factory->GetSystemFontCollection(&collection, FALSE)))
    goto done;

  for (UINT32 i = 0; i < collection->GetFontFamilyCount(); ++i)
  {
    IDWriteFontFamily* family = nullptr;
    IDWriteLocalizedStrings* names = nullptr;
    UINT32 index = 0;
    UINT32 length = 0;
    BOOL exists = FALSE;
    bool added = false;

    if (FAILED(collection->GetFontFamily(i, &family)))
      goto done;
    if (FAILED(family->GetFamilyNames(&names)))
    {
      family->Release();
      goto done;
    }
    names->FindLocaleName(L"zh-CN", &index, &exists);
    if (!exists)
      index = 0;
    if (SUCCEEDED(names->GetStringLength(index, &length)))
    {
      std::vector<wchar_t> text(static_cast<size_t>(length) + 1);
      if (SUCCEEDED(names->GetString(index, text.data(), length + 1)))
        added = add(context, text.data(), length);
    }
    names->Release();
    family->Release();
    if (!added)
      goto done;
  }
  ok = true;

done:
  if (collection != nullptr)
    collection->Release();
  if (factory != nullptr)
    factory->Release();
  FreeLibrary(module);
  return ok;
}
