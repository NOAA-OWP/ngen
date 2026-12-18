#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)
#define SOURCE_LOC " (" __FILE__ ":" TOSTRING(__LINE__) ")"
// ^ Credit https://www.decompile.com/cpp/faq/file_and_line_error_string.htm

#include "test_bmi_cpp.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>
#include <math.h>
#include <numeric>
#include <stdexcept>

std::string TestBmiCpp::GetComponentName(){
  return "Testing BMI C++ Model";
}

double TestBmiCpp::GetCurrentTime(){
  return current_model_time;
}

double TestBmiCpp::GetEndTime(){
  double time = this->GetStartTime();
  time += this->num_time_steps * this->time_step_size;
  return time;
}

int TestBmiCpp::GetGridRank(const int grid){
  if (grid == 0) {
      return 1;
  }
  else if (grid == 1 && this->use_grid_var) {
      return 2;
  }
  else {
    throw std::runtime_error("Rank requested for non-existent grid." SOURCE_LOC);
  }
}

int TestBmiCpp::GetGridSize(const int grid){
  if (grid == 0) {
      return 1;
  }
  else if (grid == 1 && this->use_grid_var) {
      // Zero until `grid_1_shape` is set, which is what makes a variable on this grid
      // report no storage: a model can declare a thing it has nowhere to put yet.
      return this->grid_1_shape[0] * this->grid_1_shape[1];
  }
  else {
    throw std::runtime_error("Size requested for non-existent grid." SOURCE_LOC);
  }
}

std::string TestBmiCpp::GetGridType(const int grid){
  if (grid == 0) {
      return "scalar";
  }
  else {
    throw std::runtime_error("Type requested for non-existent grid." SOURCE_LOC);
  }
}


std::vector<std::string> TestBmiCpp::GetInputVarNames(){
  return input_var_names;  
}
std::vector<std::string> TestBmiCpp::GetOutputVarNames(){
  return output_var_names;
}
int TestBmiCpp::GetInputItemCount(){
  return input_var_names.size();
}
int TestBmiCpp::GetOutputItemCount(){
  return output_var_names.size();
}

double TestBmiCpp::GetStartTime(){
  return 0.0;
}

double TestBmiCpp::GetTimeStep(){
  return this->time_step_size;
}

std::string TestBmiCpp::GetTimeUnits(){
  return "s";
}

void TestBmiCpp::GetValue(std::string name, void* dest){
  //FIXME inds should be related to var size???
  int num_elements = this->GetVarNbytes(name)/this->GetVarItemsize(name);
  std::vector<int> indicies(num_elements);
  std::iota (std::begin(indicies), std::end(indicies), 0);
  this->GetValueAtIndices(name, dest, indicies.data(), indicies.size());
}

void TestBmiCpp::GetValueAtIndices(std::string name, void* dest, int* inds, int count){
  if (count < 1)
    throw std::runtime_error(std::string("Illegal count ") + std::to_string(count) + std::string(" provided to SetValueAtIndices(name, dest, inds, count)" SOURCE_LOC));

  void *ptr;
  std::string type;
  ptr = this->GetValuePtr(name);
  type = this->GetVarType(name);

  // Thought about making a small template function to handle these, but you'd
  // have to do one of the casts first anyway...refactor?
  if(type == BMI_TYPE_NAME_DOUBLE){
    double* out = static_cast<double*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<double*>(ptr)[inds[i]];
    }
    return;
  }

  if (type == BMI_TYPE_NAME_INT) {
    int* out = static_cast<int*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<int*>(ptr)[inds[i]];
    }
    return;
  }

  if (type == BMI_TYPE_NAME_FLOAT) {
    float* out = static_cast<float*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<float*>(ptr)[inds[i]];
    }
    return;
  }

  if (type == BMI_TYPE_NAME_LONG) {
    long* out = static_cast<long*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<long*>(ptr)[inds[i]];
    }
    return;
  }

  if (type == "int64") {
    int64_t* out = static_cast<int64_t*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<int64_t*>(ptr)[inds[i]];
    }
    return;
  }

  if (type == "char") {
    char* out = static_cast<char*>(dest);
    for (size_t i = 0; i < count; ++i) {
      out[i] = static_cast<char*>(ptr)[inds[i]];
    }
    return;
  }

}

void* TestBmiCpp::GetValuePtr(std::string name){
  if (name == "INPUT_VAR_1") {
    return this->input_var_1.get();
  }
  if (name == "INPUT_VAR_2") {
    return this->input_var_2.get();
  }
  if (name == "OUTPUT_VAR_1") {
    return this->output_var_1.get();
  }
  if (name == "OUTPUT_VAR_2") {
    return this->output_var_2.get();
  }
  if (use_input_array && name == "INPUT_VAR_3") {
    return this->input_var_3.get();
  }
  if (use_output_array && name == "OUTPUT_VAR_3") {
    return this->output_var_3.get();
  }
  if (name == "PARAM_ARRAY") {
    return this->param_array.get();
  }
  if (echo_input_array && name == "ECHO_VAR_3") {
    return this->echo_var_3.get();
  }

  if (tagged_output_count > 0 && name == "TAG") {
    return this->instance_tag.get();
  }
  for (int n = 1; n <= tagged_output_count; ++n) {
    if (name == "OUTPUT_TAG_" + std::to_string(n)) {
      return &this->output_tags.get()[n - 1];
    }
  }

  if (use_model_params) {
    if (name == "OUTPUT_VAR_4") {
      return this->output_var_4.get();
    }
    if (name == "OUTPUT_VAR_5") {
      return this->output_var_5.get();
    }
    if (name == "MODEL_VAR_1") {
      return this->model_var_1.get();
    }
    if (name == "MODEL_VAR_2") {
      return this->model_var_2.get();
    }
    if (name == "MODEL_VAR_WHOLE") {
      return this->model_var_whole.get();
    }
  }

  if (this->use_grid_var) {
    if (name == "grid_1_shape") {
      return this->grid_1_shape;
    }
    if (name == "GRID_VAR_1") {
      return this->grid_var_1.get();
    }
  }

  if (name == NGEN_MASS_STORED) {
    return &this->mass_stored;
  }
  if (name == NGEN_MASS_LEAKED) {
    return &this->mass_leaked;
  }
  if (name == NGEN_MASS_IN) {
    return this->input_var_1.get();
  }
  if (name == NGEN_MASS_OUT) {
    return this->output_var_1.get();
  }

  // Serialization support. CREATE / FREE are deliberately absent
  // here — they're action signals that carry no stored value. A
  // caller reaching for a pointer to a trigger hits the throw below,
  // which matches the "this isn't a readable variable" semantic.
  if (name == NGEN_SERIALIZATION_SIZE) {
    return &this->serialized_size_var;
  }
  if (name == NGEN_SERIALIZATION_STATE) {
    return this->serialized_state_.data();
  }

  // Simple-path SIZE canary — see the field's declaration comment.
  if (name == "test::serialization_32bit") {
    return &this->serialized_size_32bit_var;
  }

  throw std::runtime_error("GetValuePtr called for unknown variable: "+name);
}

int TestBmiCpp::GetVarItemsize(std::string name){
  // Triggers (create/free) have no stored value, so reporting a
  // per-element byte size is meaningless. Throw here for the same
  // reason GetVarNbytes does: the protocol never asks, and any
  // external caller gets a real signal rather than a made-up 4-byte
  // answer.
  if (name == NGEN_SERIALIZATION_CREATE || name == NGEN_SERIALIZATION_FREE) {
    throw std::runtime_error(
        "GetVarItemsize: trigger variable \"" + name + "\" has no byte size" SOURCE_LOC);
  }
  std::map<std::string,int>::const_iterator iter = this->type_sizes.find(this->GetVarType(name));
  if(iter != this->type_sizes.end()){
    return iter->second;
  }
  throw std::runtime_error("Item \""+name+"\" has illegal type \""+(this->GetVarType(name))+"\"!" SOURCE_LOC);
}

std::string TestBmiCpp::GetVarLocation(std::string name){
  auto iter = std::find(this->output_var_names.begin(), this->output_var_names.end(), name);
  if(iter != this->output_var_names.end()){
    //WHY??? just return *iter;
    return this->output_var_locations[iter - this->output_var_names.begin()];
  }
  iter = std::find(this->input_var_names.begin(), this->input_var_names.end(), name);
  if(iter != this->input_var_names.end()){
    return this->input_var_locations[iter - this->input_var_names.begin()];
  }
  iter = std::find(this->model_var_names.begin(), this->model_var_names.end(), name);
  if(iter != this->model_var_names.end()){
    return this->model_var_locations[iter - this->model_var_names.begin()];
  }
  // Serialization reserved names are deliberately NOT handled here:
  // they have no spatial semantics and the protocol never queries
  // GetVarLocation. Fall through to the "unknown variable" throw.
  throw std::runtime_error("GetVarLocation called for non-existent variable: "+name+"" SOURCE_LOC);
}

int TestBmiCpp::GetVarNbytes(std::string name){
  if (name == NGEN_SERIALIZATION_STATE) {
    return this->serialized_size_var;
  }
  // Trigger variables (create/free) carry no storage — they're
  // action signals. GetVarItemsize throws for them too; catching
  // here just lets the error message point at Nbytes explicitly.
  if (name == NGEN_SERIALIZATION_CREATE || name == NGEN_SERIALIZATION_FREE) {
    throw std::runtime_error(
        "GetVarNbytes: trigger variable \"" + name + "\" has no byte size" SOURCE_LOC);
  }
  int item_size = this->GetVarItemsize(name);

  // this will never actually get used, but mimicing the C version...
  // if a different item_count isn't found below, the call above will have already thrown.
  int item_count = -1; 

  // A variable on a grid holds as many values as the grid has, which is none until it is
  // sized. Asked of the grid rather than of the declared count, which cannot know.
  if (name == "GRID_VAR_1") {
    return item_size * this->GetGridSize(1);
  }

  auto iter = std::find(this->output_var_names.begin(), this->output_var_names.end(), name);
  if(iter != this->output_var_names.end()){
    item_count = this->output_var_item_count[iter - this->output_var_names.begin()];
  }
  iter = std::find(this->input_var_names.begin(), this->input_var_names.end(), name);
  if(iter != this->input_var_names.end()){
    item_count = this->input_var_item_count[iter - this->input_var_names.begin()];
  }
  iter = std::find(this->model_var_names.begin(), this->model_var_names.end(), name);
  if(iter != this->model_var_names.end()){
    item_count = this->model_var_item_count[iter - this->model_var_names.begin()];
  }
  iter = std::find(this->mass_balance_var_names.begin(), this->mass_balance_var_names.end(), name);
  if(iter != this->mass_balance_var_names.end()){
    item_count = 1;
  }
  iter = std::find(this->serialization_var_names.begin(), this->serialization_var_names.end(), name);
  if(iter != this->serialization_var_names.end()){
    item_count = 1;
  }
  if (name == "test::serialization_32bit") {
    item_count = 1;
  }
  if(item_count == -1){
    // This is probably impossible to reach--the same conditions above failing will cause a throw
    // in GetVarItemSize --> GetVarType (called earlier) instead.
    throw std::runtime_error("GetVarNbytes called for non-existent variable: "+name+"" SOURCE_LOC );
  }
  return item_size * item_count;
}

std::string TestBmiCpp::GetVarType(std::string name){
  auto iter = std::find(this->output_var_names.begin(), this->output_var_names.end(), name);
  if(iter != this->output_var_names.end()){
    return this->output_var_types[iter - this->output_var_names.begin()];
  }
  iter = std::find(this->input_var_names.begin(), this->input_var_names.end(), name);
  if(iter != this->input_var_names.end()){
    return this->input_var_types[iter - this->input_var_names.begin()];
  }
  iter = std::find(this->model_var_names.begin(), this->model_var_names.end(), name);
  if(iter != this->model_var_names.end()){
    return this->model_var_types[iter - this->model_var_names.begin()];
  }
  iter = std::find(this->mass_balance_var_names.begin(), this->mass_balance_var_names.end(), name);
  if(iter != this->mass_balance_var_names.end()){
    return this->mass_balance_var_types[iter - this->mass_balance_var_names.begin()];
  }
  iter = std::find(this->serialization_var_names.begin(), this->serialization_var_names.end(), name);
  if(iter != this->serialization_var_names.end()){
    return this->serialization_var_types[iter - this->serialization_var_names.begin()];
  }
  // Simple-path SIZE canary — see the field's declaration comment.
  if (name == "test::serialization_32bit") {
    return "int";
  }
  throw std::runtime_error("GetVarType called for non-existent variable: "+name+"" SOURCE_LOC );
}

std::string TestBmiCpp::GetVarUnits(std::string name){
  auto iter = std::find(this->output_var_names.begin(), this->output_var_names.end(), name);
  if(iter != this->output_var_names.end()){
    return this->output_var_units[iter - this->output_var_names.begin()];
  }
  iter = std::find(this->input_var_names.begin(), this->input_var_names.end(), name);
  if(iter != this->input_var_names.end()){
    return this->input_var_units[iter - this->input_var_names.begin()];
  }
  iter = std::find(this->model_var_names.begin(), this->model_var_names.end(), name);
  if(iter != this->model_var_names.end()){
    return this->model_var_units[iter - this->model_var_names.begin()];
  }
  iter = std::find(this->mass_balance_var_names.begin(), this->mass_balance_var_names.end(), name);
  if(iter != this->mass_balance_var_names.end()){
    return this->mass_balance_var_units[iter - this->mass_balance_var_names.begin()];
  }
  iter = std::find(this->serialization_var_names.begin(), this->serialization_var_names.end(), name);
  if(iter != this->serialization_var_names.end()){
    return this->serialization_var_units[iter - this->serialization_var_names.begin()];
  }
  throw std::runtime_error("GetVarUnits called for non-existent variable: "+name+"" SOURCE_LOC);
}

void TestBmiCpp::Initialize(std::string file){
  if (file == "")
    throw std::runtime_error("No configuration file path provided.");

  this->read_init_config(file);

  this->current_model_time = this->GetStartTime();

  // If neither of these is read from config (remain 0 as initialized), fall back to default for ts count
  if (this->num_time_steps == 0 && this->model_end_time == 0) {
      this->num_time_steps = DEFAULT_TIME_STEP_COUNT;
  }
  // Now at least one must be set
  assert(this->model_end_time != 0 || this->num_time_steps != 0);
  // Whenever end time is not already set here, derive based on num_time_steps
  if (this->model_end_time == 0) {
      assert(this->num_time_steps != 0);
      this->model_end_time = this->current_model_time + (this->num_time_steps * this->time_step_size);
  }
  assert(this->model_end_time != 0);
  if (this->num_time_steps == 0) {
      this->num_time_steps = floor((this->model_end_time - this->current_model_time) / this->time_step_size);
  }

  this->input_var_1 = std::make_unique<double>(0);
  this->input_var_2 = std::make_unique<double>(0);
  this->output_var_1 = std::make_unique<double>(0);
  this->output_var_2 = std::make_unique<double>(0);

  // A model parameter of several items, always declared. A parameter advertises itself in the
  // model's own variable table and in neither GetInputVarNames nor GetOutputVarNames -- that
  // is what makes it a parameter -- so adding one changes nothing about what a configuration
  // naming no variables reads or writes, and no config has to ask for it.
  this->param_array = std::make_unique<double[]>(PARAM_ARRAY_ITEMS);
  for (int n = 0; n < PARAM_ARRAY_ITEMS; ++n) {
    this->param_array.get()[n] = 0;
  }
  this->model_var_names.push_back("PARAM_ARRAY");
  this->model_var_types.push_back("double");
  this->model_var_units.push_back("m");
  this->model_var_locations.push_back("node");
  this->model_var_item_count.push_back(PARAM_ARRAY_ITEMS);
  this->model_var_grids.push_back(1);

}

void TestBmiCpp::SetValueAtIndices(std::string name, int* inds, int len, void* src){
  if (len < 1)
    throw std::runtime_error(std::string("Illegal count ") + std::to_string(len) + std::string(" provided to SetValueAtIndices(name, dest, inds, count)" SOURCE_LOC));

  void* ptr;
  ptr = this->GetValuePtr(name);
  std::string type = this->GetVarType(name);

  if (type == BMI_TYPE_NAME_DOUBLE) {
    double* in = static_cast<double*>(ptr);
    for (size_t i = 0; i < len; ++i) {
      in[inds[i]] = static_cast<double*>(src)[i];
    }
  } else if (type == BMI_TYPE_NAME_INT) {
    int* in = static_cast<int*>(ptr);
    for (size_t i = 0; i < len; ++i) {
      in[inds[i]] = static_cast<int*>(src)[i];
    }
  } else if (type == BMI_TYPE_NAME_FLOAT) {
    float* in = static_cast<float*>(ptr);
    for (size_t i = 0; i < len; ++i) {
      in[inds[i]] = static_cast<float*>(src)[i];
    }
  } else if (type == BMI_TYPE_NAME_LONG) {
    long* in = static_cast<long*>(ptr);
    for (size_t i = 0; i < len; ++i) {
      in[inds[i]] = static_cast<long*>(src)[i];
    }
  } else if (type == "int64") {
    int64_t* in = static_cast<int64_t*>(ptr);
    for (size_t i = 0; i < len; ++i) {
      in[inds[i]] = static_cast<int64_t*>(src)[i];
    }
  }
}

void TestBmiCpp::SetValue(std::string name, void* src){
  if (name == NGEN_SERIALIZATION_CREATE) {
    this->create_serialization();
    return;
  }
  if (name == NGEN_SERIALIZATION_FREE) {
    this->free_serialization();
    return;
  }
  if (name == NGEN_SERIALIZATION_STATE) {
    // A caller must provide the payload size via SetValue(NGEN_SERIALIZATION_SIZE, ...)
    // before a deserialize_state trigger.
    // deserialize_state validates against the fixed
    // layout size internally in this test model
    this->deserialize_state(static_cast<const char*>(src),
                            this->serialized_size_var);
    return;
  }

  void *dest = this->GetValuePtr(name);
  int nbytes = this->GetVarNbytes(name);
  std::memcpy (dest, src, nbytes);

  // Re-sizing a grid re-sizes what sits on it. @see size_grid_1
  if (name == "grid_1_shape") {
    this->size_grid_1();
  }

  // This model derives its tagged outputs from TAG, so setting TAG moves them immediately
  // rather than leaving them stale until the next update.
  if (name == "TAG") {
    this->recompute_tags();
  }
  // The same for the two model parameters, each of which is echoed by an output.
  if (name == "MODEL_VAR_1" && this->output_var_4 != nullptr) {
    *this->output_var_4 = *this->model_var_1;
  }
  if (name == "MODEL_VAR_2" && this->output_var_5 != nullptr) {
    *this->output_var_5 = *this->model_var_2;
  }
}

void TestBmiCpp::recompute_tags(){
  for (int n = 1; n <= this->tagged_output_count; ++n) {
    // Which instance, and which of its tagged outputs. Constant across steps: a tagged value
    // answers "who, and which", and OUTPUT_VAR_1 is what shows whether a value is current.
    this->output_tags.get()[n - 1] =
        static_cast<int>(*this->instance_tag) * TAG_STRIDE + n;
  }
}

void TestBmiCpp::Update(){
  this->UpdateUntil(this->current_model_time + this->time_step_size);
}

void TestBmiCpp::UpdateUntil(double future_time){
  this->run((long)(future_time - this->current_model_time));
  if (this->current_model_time != future_time)
    this->current_model_time = future_time;
}

void TestBmiCpp::Finalize(){
  return;
}

int TestBmiCpp::GetGridEdgeCount(const int grid){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
int TestBmiCpp::GetGridFaceCount(const int grid){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridEdgeNodes(const int grid, int* edge_nodes){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridFaceEdges(const int grid, int* face_edges){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridFaceNodes(const int grid, int* face_nodes){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
int TestBmiCpp::GetGridNodeCount(const int grid){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridNodesPerFace(const int grid, int* nodes_per_face){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridOrigin(const int grid, double* origin){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridShape(const int grid, int* shape){
  if (grid == 1 && this->use_grid_var) {
    shape[0] = this->grid_1_shape[0];
    shape[1] = this->grid_1_shape[1];
    return;
  }
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridSpacing(const int grid, double* spacing){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridX(const int grid, double* x){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridY(const int grid, double* y){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
void TestBmiCpp::GetGridZ(const int grid, double* z){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}
int TestBmiCpp::GetVarGrid(std::string name){
  throw std::logic_error("Not implemented." SOURCE_LOC);
}

void TestBmiCpp::read_init_config(std::string config_file)
{
  std::ifstream config_stream(config_file);
  if (!config_stream.is_open())
    throw std::runtime_error("Invalid config file \""+config_file+"\"" SOURCE_LOC);

  // TODO: may need to add other variables to track that everything that was required was properly set

  // Keep track of whether required values were set in config
  bool is_epoch_start_time_set = false;

  std::string config_line;
  while (std::getline(config_stream, config_line)) {
    // Files written on Windows end lines with "\r\n"; getline only strips the "\n"
    if (!config_line.empty() && config_line.back() == '\r')
      config_line.pop_back();

    // Split "key=value" at the first '='. A line with no '=' has a key and an empty value.
    const size_t separator_pos = config_line.find('=');
    const std::string param_key = config_line.substr(0, separator_pos);
    const std::string param_value = (separator_pos == std::string::npos) ? "" : config_line.substr(separator_pos + 1);

#if DEGUG >= 1
    std::cout<<"Config Value - Param: '"<<param_key<<"' | Value: '"<<param_value<<"'"<<std::endl;
#endif

    if (param_key == "epoch_start_time") {
      this->epoch_start_time = strtol(param_value.c_str(), NULL, 10);
      is_epoch_start_time_set = true;
      continue;
    }
    if (param_key == "num_time_steps") {
      this->num_time_steps = (int)strtol(param_value.c_str(), NULL, 10);
      continue;
    }
    if (param_key == "time_step_size") {
      this->time_step_size = (int)strtol(param_value.c_str(), NULL, 10);
      continue;
    }
    if (param_key == "model_end_time") {
      this->time_step_size = (int)strtol(param_value.c_str(), NULL, 10);
      continue;
    }
    if (param_key == "echo_input_array") {
      // Implies the input array, since there is nothing to echo without it.
      this->use_input_array = true;
      this->echo_input_array = true;
    }
    if (param_key == "use_input_array") {
      this->use_input_array = true;
    }
    if (param_key == "use_output_array") {
      this->use_output_array = true;
    }
    if (param_key == "use_grid_var") {
      this->use_grid_var = true;
      continue;
    }
    if (param_key == "use_model_params") {
      this->use_model_params = true;
    }
    if (param_key == "create_tagged_outputs") {
      this->tagged_output_count = (int)strtol(param_value.c_str(), NULL, 10);
    }
  }

  if (!is_epoch_start_time_set) {
    throw std::runtime_error("Config param 'epoch_start_time' not found in config file" SOURCE_LOC);
  }

#if DEGUG >= 1
  std::cout<<"All TestBmiCpp config params present; finished parsing config"<<std::endl;
#endif

  // Declare whatever optional variables the config asked for. Every flag this reads is
  // already on `this`; the three passed are the ones set_usage also records.
  if(use_input_array || use_output_array || use_model_params || use_grid_var ||
     tagged_output_count > 0){
    set_usage(use_input_array, use_output_array, use_model_params);
  }
}

void TestBmiCpp::read_file_line_counts(std::string file_name, int* line_count, int* max_line_length)
{
  *line_count = 0;
  *max_line_length = 0;
  int current_line_length = 0;
  FILE* fp = fopen(file_name.c_str(), "r");
  // Ensure exists
  if (fp == NULL) {
    throw std::runtime_error("Configuration file does not exist." SOURCE_LOC);
  }
  int seen_non_whitespace = 0;
  int c; //EOF is a negative constant...and char may be either signed OR unsigned
  //depending on the compiler, system, achitectured, ect.  So there are cases
  //where this loop could go infinite comparing EOF to unsigned char
  //the return of fgetc is int, and should be stored as such!
  //https://stackoverflow.com/questions/35356322/difference-between-int-and-char-in-getchar-fgetc-and-putchar-fputc
  for (c = fgetc(fp); c != EOF; c = fgetc(fp)) {
    // keep track if this line has seen any char other than space or tab
    if (c != ' ' && c != '\t' && c != '\n')
      seen_non_whitespace++;
    // Update line count, reset non-whitespace count, adjust max_line_length (if needed), and reset current line count
    if (c == '\n') {
      *line_count += 1;
      seen_non_whitespace = 0;
      if (current_line_length > *max_line_length)
        *max_line_length = current_line_length;
      current_line_length = 0;
    }
    else {
      current_line_length += 1;
    }
  }
  fclose(fp);

  // If we saw some non-whitespace char on last line, assume last line didn't have its own \n, so count needs to be
  // incremented by 1.
  if (seen_non_whitespace > 0) {
    *line_count += 1;
  }

  // Before returning, increment the max line length by 1, since the \n will be on the line also.
  *max_line_length += 1;
}



void TestBmiCpp::run(long dt)
{  
    if (dt == this->time_step_size) {
        *this->output_var_1 = *this->input_var_1;
        *this->output_var_2 = 2.0 * *this->input_var_2;
    }
    else {
        *this->output_var_1 = *this->input_var_1 * (double) dt / this->time_step_size;
        *this->output_var_2 = 2.0 * *this->input_var_2 * (double) dt / this->time_step_size;
    }
    if(use_output_array){ //set some data for the output array
      this->output_var_3.get()[0] += 1;
      this->output_var_3.get()[1] += 2;
      this->output_var_3.get()[2] += 3;
    }
    if(echo_input_array){ //echo the input array back, value for value and unchanged
      for (int n = 0; n < 3; ++n) {
        this->echo_var_3.get()[n] = this->input_var_3.get()[n];
      }
    }
    if (this->use_model_params) {
        *this->output_var_4 = *this->model_var_1;
        *this->output_var_5 = *this->model_var_2 * 1.0;
    }
    this->current_model_time += (double)dt;
    this->recompute_tags();
    this->mass_stored = *this->output_var_1 - *this->input_var_1;
    this->mass_leaked = 0;
}

void TestBmiCpp::create_serialization() {
    serialized_state_.clear();
    serialized_state_.reserve(serialized_state_bytes());
    //serialization visitor, range copy into the buffer
    //in visitor order.
    visit_serialization_fields([&](const auto* data) {
        const char* p = reinterpret_cast<const char*>(data);
        serialized_state_.insert(serialized_state_.end(), p, p + sizeof(*data));
        return sizeof(*data);
    });
    serialized_size_var = static_cast<int64_t>(serialized_state_.size());
}

void TestBmiCpp::free_serialization() {
    serialized_state_.clear();
    serialized_size_var = 0;
}

void TestBmiCpp::deserialize_state(const char* data, int64_t size) {
    // Validate the caller's payload against the layout this model
    // version knows how to read. A mismatch is a hard error — callers
    // should be restoring a record produced by the same model version.
    if (size != static_cast<int64_t>(serialized_state_bytes())) {
        throw std::runtime_error(
            "deserialize_state: payload size " + std::to_string(size) +
            " does not match expected layout size " +
            std::to_string(serialized_state_bytes()) +
            " for this test model version.");
    }
    size_t offset = 0;
    //de-serialization vistitor, iterate buffer in
    //visitor order, copy into fields.
    visit_serialization_fields([&](auto* dest) {
        std::memcpy(dest, data + offset, sizeof(*dest));
        offset += sizeof(*dest);
        return sizeof(*dest);
    });
}
