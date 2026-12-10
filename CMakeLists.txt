cmake_minimum_required(VERSION 3.22) # 3.22: ENVIRONMENT_MODIFICATION за тестовете

project(LibrarySystem VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Модулите на Qt, които използваме:
#   Widgets - прозорци, бутони, таблици
#   Sql     - връзка с базата данни (драйвер QSQLITE)
#   Test    - автоматични тестове (Qt Test)
#   PrintSupport - печат и запис на справките в PDF (QPrinter)
find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Test PrintSupport)

# Включва AUTOMOC (генерира код за Q_OBJECT, сигнали и слотове) и др.
qt_standard_project_setup()

# ---------------------------------------------------------------------
# librarycore: цялата логика без прозорците (база данни, а по-късно
# repository и service класовете). Отделена е в библиотека, за да я
# ползват И приложението, И тестовете - тестовете не трябва да отварят
# прозорци.
# ---------------------------------------------------------------------
qt_add_library(librarycore STATIC
    src/database.h
    src/database.cpp
    src/isbn.h
    src/isbn.cpp
    src/material.h
    src/material.cpp
    src/materialrepository.h
    src/materialrepository.cpp
    src/categoryrepository.h
    src/categoryrepository.cpp
    src/reader.h
    src/readerrepository.h
    src/readerrepository.cpp
    src/loan.h
    src/loanrules.h
    src/loanrules.cpp
    src/loanservice.h
    src/loanservice.cpp
    src/report.h
    src/reportservice.h
    src/reportservice.cpp
    src/reportexport.h
    src/reportexport.cpp
    src/sqlutil.h
)
target_include_directories(librarycore PUBLIC src)
target_link_libraries(librarycore PUBLIC Qt6::Core Qt6::Sql)

# schema.sql се вгражда в самата програма като ресурс (":/sql/schema.sql"),
# така че .exe файлът не зависи от външен .sql файл.
qt_add_resources(librarycore "schema"
    PREFIX "/"
    FILES sql/schema.sql
)

# ---------------------------------------------------------------------
# Приложението (графичният интерфейс).
# WIN32 = без черен конзолен прозорец под Windows.
# ---------------------------------------------------------------------
qt_add_executable(LibrarySystem WIN32
    src/main.cpp
    src/datetableitem.h
    src/mainwindow.h
    src/mainwindow.cpp
    src/materialstab.h
    src/materialstab.cpp
    src/materialdialog.h
    src/materialdialog.cpp
    src/readerstab.h
    src/readerstab.cpp
    src/readerdialog.h
    src/readerdialog.cpp
    src/loanstab.h
    src/loanstab.cpp
    src/reportstab.h
    src/reportstab.cpp
)
target_link_libraries(LibrarySystem PRIVATE librarycore Qt6::Widgets Qt6::PrintSupport)

# ---------------------------------------------------------------------
# Тестове. Стартират се от Qt Creator (Tools -> Tests) или с "ctest".
# Всеки тест е отделна програма tests/<име>.cpp.
# ---------------------------------------------------------------------
enable_testing()

function(add_library_test name)
    qt_add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE librarycore Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    # За "ctest" от командния ред: тестът трябва да намери DLL файловете на
    # Qt (папката bin се добавя към PATH), а offscreen позволява тестовете с
    # прозоречни класове да вървят и без екран (напр. на сървър за CI).
    set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_PLATFORM=set:offscreen")
endfunction()

add_library_test(tst_database)
add_library_test(tst_isbn)
add_library_test(tst_materialrepository)
add_library_test(tst_readerrepository)
add_library_test(tst_loanrules)
add_library_test(tst_loanservice)
add_library_test(tst_reportservice)
add_library_test(tst_reportexport)
add_library_test(tst_models)
add_library_test(tst_categoryrepository)

# Тест за клетката с дата от прозорците - иска и Qt Widgets.
add_library_test(tst_datetableitem)
target_link_libraries(tst_datetableitem PRIVATE Qt6::Widgets)
