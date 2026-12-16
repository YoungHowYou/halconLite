/*****************************************************************************
 * keep-alive marker
 *****************************************************************************
 *
 * CMake globs hdevengine/*.cpp, and a directory with no C++ source would fall
 * back to the placeholder body. This file only exists so the target always has
 * at least one translation unit even when a source is temporarily removed.
 *****************************************************************************/

namespace HDevEngineCpp
{
namespace internal
{
int hdevengine_translation_unit_marker() { return 0; }
} // namespace internal
} // namespace HDevEngineCpp
