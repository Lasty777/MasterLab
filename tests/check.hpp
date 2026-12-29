#pragma once
#include "common.hpp"
#include <iostream>

#define CHECK(expression) do{ if(!(expression)) throw ml::Error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + " " #expression); }while(false)
struct TestArea {
    ml::Path dir;
    TestArea() {
        dir=ml::fs::temp_directory_path()/("ml-tests-"+std::to_string(ml::newId()));
        ml::fs::create_directories(dir);
    }
    ~TestArea(){
        std::error_code err;
        if(dir.parent_path()==ml::fs::temp_directory_path() && ml::utf8(dir.filename()).starts_with("ml-tests-"))
            ml::fs::remove_all(dir,err);
    }
};
