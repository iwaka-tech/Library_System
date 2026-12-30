# ---------------------------------------------------------------------
# Сървър на дигиталната библиотека (за студентското уеб приложение).
# Ползва логиката от librarycore + cpp-httplib (third_party, MIT лиценз).
# ---------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Xml) # отговорите на PubMed и ProQuest са XML

qt_add_library(servercore STATIC
    src/apiserver.h
    src/apiserver.cpp
    src/apisessions.h
    src/apisessions.cpp
    src/aiassistant.h
    src/aiassistant.cpp
    # Кратките резюмета на книгите
    src/booksources.h
    src/booksources.cpp
    src/booksummary.h
    src/booksummary.cpp
    src/googletokenverifier.h
    src/googletokenverifier.cpp
    src/httpserver.h
    src/localserver.h
    src/localserver.cpp
    src/httpfetcher.h
    src/httpfetcher.cpp
    # Търсене в научната литература: общото...
    src/searchquery.h
    src/searchquery.cpp
    src/searchcache.h
    src/searchkeys.h
    src/searchkeys.cpp
    src/databasesearch.h
    src/databasesearch.cpp
    src/literaturesource.h
    src/literaturesource.cpp
    # ...и по един файл за всяка база
    src/scholarsearch.h
    src/scholarsearch.cpp
    src/scopussource.cpp
    src/webofsciencesource.cpp
    src/proquestsource.cpp
    src/pubmedsource.cpp
)
target_include_directories(servercore PUBLIC src third_party/cpp-httplib)
target_link_libraries(servercore PUBLIC librarycore Qt6::Core Qt6::Network Qt6::Sql Qt6::Xml)
if(WIN32)
    # httplib изисква Windows 10+ и сокетите на Windows.
    target_compile_definitions(servercore PUBLIC _WIN32_WINNT=0x0A00)
    target_link_libraries(servercore PUBLIC ws2_32)
endif()

if(MINGW)
    # httplib.h и тестовете дават обектен файл с над 32 000 секции - повече,
    # отколкото побира обикновеният формат на Windows (като /bigobj при MSVC).
    target_compile_options(servercore PUBLIC -Wa,-mbig-obj)
endif()

qt_add_executable(LibraryServer src/main.cpp)
target_link_libraries(LibraryServer PRIVATE servercore)

# „Студенти“: същият сървър с малък прозорец, за готовата папка (../package).
qt_add_executable(LibraryStudents WIN32
    desktop/main.cpp
    desktop/studentswindow.h
    desktop/studentswindow.cpp
)
target_link_libraries(LibraryStudents PRIVATE servercore Qt6::Widgets)

foreach(test tst_apiserver tst_localserver tst_searchquery tst_databasesearch tst_booksummary)
    qt_add_executable(${test} tests/${test}.cpp)
    target_link_libraries(${test} PRIVATE servercore Qt6::Test)
    add_test(NAME ${test} COMMAND ${test})
    set_tests_properties(${test} PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endforeach()
