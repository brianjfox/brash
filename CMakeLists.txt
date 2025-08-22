cmake_minimum_required(VERSION 3.16)
project(new_shell LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(brash
  src/main.cpp
  src/shell.cpp
  src/lexer.cpp
  src/parser.cpp
  src/ast.cpp
  src/executor.cpp
  src/expansion.cpp
  src/builtins.cpp
  src/util.cpp
  src/options.cpp
  src/prompt.cpp
  src/jobs.cpp
)

target_include_directories(brash PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Try to locate GNU readline and history (and curses)
find_path(READLINE_INCLUDE_DIR readline/readline.h)
find_library(READLINE_LIBRARY NAMES readline)
find_library(HISTORY_LIBRARY NAMES history)
find_library(CURSES_LIBRARY NAMES ncurses curses)

if (READLINE_INCLUDE_DIR)
  target_include_directories(brash PRIVATE ${READLINE_INCLUDE_DIR})
endif()

set(READLINE_LIBS)
if (READLINE_LIBRARY)
  list(APPEND READLINE_LIBS ${READLINE_LIBRARY})
endif()
if (HISTORY_LIBRARY)
  list(APPEND READLINE_LIBS ${HISTORY_LIBRARY})
endif()
if (CURSES_LIBRARY)
  list(APPEND READLINE_LIBS ${CURSES_LIBRARY})
endif()

if (READLINE_LIBS)
  target_link_libraries(brash ${READLINE_LIBS})
endif()
