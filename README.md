# כתר חדש
דרישות: Windows 10/11, Visual Studio 2022, CMake 3.21+, Qt 6, ו-vcpkg (משוכפל מ-GitHub) עבור HarfBuzz ו-ICU.

    cmake -S . -B build -DCMAKE_PREFIX_PATH=C:/Qt/<version>/msvc2022_64 -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
    cmake --build build --config Release
    ctest --test-dir build -C Release

לפני הרצה: windeployqt build/Release/NewTypesetter.exe

## קבלת EXE מוכן (GitHub Actions)
- כל push ל-`main`/`master` ו-Pull Request מריץ את `.github/workflows/build-exe.yml`: בנייה, בדיקות, אריזה, ובדיקת עשן (התוכנה חייבת לרוץ 10 שניות בלי לקרוס).
- ה-artifact `NewTypesetter-windows` מכיל `NewTypesetter-windows-x64.zip` וקובץ SHA-256. לחלץ ולהריץ את `NewTypesetter.exe`.
- תג בפורמט `v0.1.0` מפרסם Release עם אותם קבצים.
- חתימה דיגיטלית אופציונלית: הגדרת הסודות `WINDOWS_PFX_BASE64` ו-`WINDOWS_PFX_PASSWORD`. בלעדיהם ה-EXE לא חתום, ו-Windows SmartScreen יציג אזהרה.
