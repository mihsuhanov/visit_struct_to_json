#include "visit_struct_to_json.h"
#include <vector>
#include <iostream>

enum en {
  CLASS0 = 0,
  CLASS1 = 1,
  CLASS2 = 2
};

struct inner {
  BEGIN_VISITABLES(inner);
  VISITABLE(double, d1);
  VISITABLE(std::string, s1);
  END_VISITABLES;
};

struct test {
  BEGIN_VISITABLES(test);
  VISITABLE(double, d1);
  VISITABLE(std::vector<double>, v1);
  VISITABLE(inner, vis1);
  VISITABLE(en, en1);
  END_VISITABLES;
};

int main () {
  test ts{
    .d1 = 3.0,
    .v1 = {2.0, 6.0, 5.6788},
    .vis1 = {
      .d1 = 7.0,
      .s1 = "aboba",
    },
    .en1 = en::CLASS1,
  };
  json_utils::codec_context ectx;
  nlohmann::json j;
  json_utils::codec_status err;

  err = json_utils::encode_value(j, ts, ectx);
  
  test t2;
  err = json_utils::decode_value(j, t2, ectx);

  nlohmann::json j2;
  err = json_utils::encode_value(j2, t2, ectx);
  std::cout << j2.dump(2) << std::endl;

  std::vector<std::string> t3 = {"aboba1", "aboba2", "aboba3"};
  nlohmann::json j3;
  err = json_utils::encode_value(j3, t3, ectx);
  std::cout << j3.dump(2) << std::endl;

  return 0;
};
