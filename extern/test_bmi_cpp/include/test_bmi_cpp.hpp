#ifndef TEST_BMI_CPP_H
#define TEST_BMI_CPP_H

#include <memory>
#include <string>
#include <vector>
#include <map>
#include "bmi.hxx"
#include <iostream>
#include <cstring>

#define TRUE 1
#define FALSE 0
#define DEBUG 1

#define DEFAULT_TIME_STEP_SIZE 3600
#define DEFAULT_TIME_STEP_COUNT 24

#define INPUT_VAR_NAME_COUNT 2
#define OUTPUT_VAR_NAME_COUNT 2

/**
 * What separates the two halves of a tagged variable's value.
 *
 * `create_tagged_outputs=N` declares OUTPUT_TAG_1..N, each carrying `tag * TAG_STRIDE + n`:
 * the quotient names the instance that produced it, the remainder names which of its tagged
 * outputs it came out of.
 *
 * The remainder lets a case follow a particular value through a wiring; the quotient lets it
 * tell two instances apart. The instance number arrives through BMI rather than through the
 * framework's aliasing: `TAG` is a model parameter, set by SetValue from the realization
 * config's `model_params` block, so every instance goes on declaring the same variable names
 * and a name addressed across two of them is contested by construction.
 *
 * The stride exceeds any tagged-variable count these tests ask for, so the two halves never
 * run into one another.
 */
#define TAG_STRIDE 1000

/** How many items PARAM_ARRAY carries. @see param_array */
#define PARAM_ARRAY_ITEMS 3

#define BMI_TYPE_NAME_DOUBLE "double"
#define BMI_TYPE_NAME_FLOAT "float"
#define BMI_TYPE_NAME_INT "int"
#define BMI_TYPE_NAME_SHORT "short"
#define BMI_TYPE_NAME_LONG "long"

#define NGEN_MASS_IN "ngen::mass_in"
#define NGEN_MASS_OUT "ngen::mass_out"
#define NGEN_MASS_STORED "ngen::mass_stored"
#define NGEN_MASS_LEAKED "ngen::mass_leaked"

#define NGEN_SERIALIZATION_CREATE "ngen::serialization_create"
#define NGEN_SERIALIZATION_FREE   "ngen::serialization_free"
#define NGEN_SERIALIZATION_SIZE   "ngen::serialization_size"
#define NGEN_SERIALIZATION_STATE  "ngen::serialization_state"

class TestBmiCpp : public bmi::Bmi {
    public:
        /**
        * Create a new model data struct instance, allocating memory for the struct itself but not any pointers within it.
        *
        * The ``time_step_size`` member is set to a defined default.  All other members are set to ``0`` or ``NULL`` (for
        * pointers).
        *
        * @return Pointer to the newly created @ref test_bmi_c_model struct instance in memory.
        */
        TestBmiCpp(bool input_array = false, bool output_array = false, bool model_params = false):
            use_input_array(input_array), use_output_array(output_array), use_model_params(model_params)
        {
            set_usage(input_array, output_array, model_params);
        };

        virtual void Initialize(std::string config_file) override;
        virtual void Update() override;
        virtual void UpdateUntil(double time) override;
        virtual void Finalize() override;

        // Model information functions.
        virtual std::string GetComponentName() override;
        virtual int GetInputItemCount() override;
        virtual int GetOutputItemCount() override;
        virtual std::vector<std::string> GetInputVarNames() override;
        virtual std::vector<std::string> GetOutputVarNames() override;

        // Variable information functions
        virtual int GetVarGrid(std::string name) override;
        virtual std::string GetVarType(std::string name) override;
        virtual std::string GetVarUnits(std::string name) override;
        virtual int GetVarItemsize(std::string name) override;
        virtual int GetVarNbytes(std::string name) override;
        virtual std::string GetVarLocation(std::string name) override;

        virtual double GetCurrentTime() override;
        virtual double GetStartTime() override;
        virtual double GetEndTime() override;
        virtual std::string GetTimeUnits() override;
        virtual double GetTimeStep() override;

        // Variable getters
        virtual void GetValue(std::string name, void *dest) override;
        virtual void *GetValuePtr(std::string name) override;
        virtual void GetValueAtIndices(std::string name, void *dest, int *inds, int count) override;

        // Variable setters
        virtual void SetValue(std::string name, void *src) override;
        virtual void SetValueAtIndices(std::string name, int *inds, int count, void *src) override;

        // Grid information functions
        virtual int GetGridRank(const int grid) override;
        virtual int GetGridSize(const int grid) override;
        virtual std::string GetGridType(const int grid) override;

        virtual void GetGridShape(const int grid, int *shape) override;
        virtual void GetGridSpacing(const int grid, double *spacing) override;
        virtual void GetGridOrigin(const int grid, double *origin) override;

        virtual void GetGridX(int grid, double *x) override;
        virtual void GetGridY(const int grid, double *y) override;
        virtual void GetGridZ(const int grid, double *z) override;

        virtual int GetGridNodeCount(const int grid) override;
        virtual int GetGridEdgeCount(const int grid) override;
        virtual int GetGridFaceCount(const int grid) override;

        virtual void GetGridEdgeNodes(const int grid, int *edge_nodes) override;
        virtual void GetGridFaceEdges(const int grid, int *face_edges) override;
        virtual void GetGridFaceNodes(const int grid, int *face_nodes) override;
        virtual void GetGridNodesPerFace(const int grid, int *nodes_per_face) override;



    private:

    /**
     * Give GRID_VAR_1 storage matching grid 1's current extents, and zero it.
     *
     * Called once when the grid variable is declared and again whenever `grid_1_shape` is
     * written, which is what makes setting a shape mean something: a model re-sizing a grid
     * re-sizes what sits on it. A shape of no extent leaves no storage, which is how a
     * variable can be declared with nowhere to put a value.
     */
    inline void size_grid_1() {
        const int items = this->grid_1_shape[0] * this->grid_1_shape[1];
        this->grid_var_1 = items > 0 ? std::make_unique<double[]>(items) : nullptr;
        for (int i = 0; i < items; ++i) this->grid_var_1.get()[i] = 0.0;
    }

        inline void set_usage(bool input_array = false, bool output_array = false,
                              bool model_params = false){
            use_input_array = input_array;
            use_output_array = output_array;
            use_model_params = model_params;
            //NOTE use the correct array constructor here or things get weird
            //make_unique<double>(3) will give a unique pointer to a single double initialized to 3
            //make_unique<double[]>(3) will give a unique pointer to an array of 3 doubles, default initialized
            if( use_input_array ){ //Add input_var_3 array to required inputs
                this->input_var_3 = std::make_unique<double[]>(3);
                this->input_var_3.get()[0] = 0;
                this->input_var_3.get()[1] = 0;
                this->input_var_3.get()[2] = 0;
                std::cout<<"USING INPUT ARRAY\n";
                input_var_names.push_back("INPUT_VAR_3");
                input_var_types.push_back("double");
                input_var_units.push_back("mm");
                input_var_locations.push_back("node");
                input_var_item_count.push_back(3); //an array of 3 values
                input_var_grids.push_back(1);
            }
            if( echo_input_array ){
                // What INPUT_VAR_3 was fed, echoed value for value and unchanged, which is the
                // only way to see from outside what a model was handed for an ARRAY input.
                //
                // Behind a flag of its own rather than following `use_input_array`, since an
                // extra output changes what a configuration naming none of them writes: the
                // default is the last module's outputs.
                //
                // Declared in the same units INPUT_VAR_3 is, so a read of the echo compares
                // against what was sent without a conversion in between.
                this->echo_var_3 = std::make_unique<double[]>(3);
                this->echo_var_3.get()[0] = 0;
                this->echo_var_3.get()[1] = 0;
                this->echo_var_3.get()[2] = 0;
                output_var_names.push_back("ECHO_VAR_3");
                output_var_types.push_back("double");
                output_var_units.push_back("mm");
                output_var_locations.push_back("node");
                output_var_item_count.push_back(3);
                output_var_grids.push_back(1);
            }
            if( use_grid_var ){
                // An input on a grid. How many items it holds is the grid's to say, not this
                // list's -- @see GetVarNbytes -- so `grid_1_shape` is what sizes it, and a
                // shape of no extent leaves it with no storage at all.
                input_var_names.push_back("GRID_VAR_1");
                input_var_types.push_back("double");
                input_var_units.push_back("mm");
                input_var_locations.push_back("node");
                input_var_item_count.push_back(0);  // the grid decides; @see GetVarNbytes
                input_var_grids.push_back(1);

                model_var_names.push_back("grid_1_shape");
                model_var_types.push_back("int");
                model_var_units.push_back("none");
                model_var_locations.push_back("node");
                model_var_item_count.push_back(2);
                model_var_grids.push_back(0);

                size_grid_1();
            }
            if( use_output_array ){ //Add output_var_3 array to required outputs
                this->output_var_3 = std::make_unique<double[]>(3);
                this->output_var_3.get()[0] = 0;
                this->output_var_3.get()[1] = 0;
                this->output_var_3.get()[2] = 0;
                std::cout<<"USING OUTPUT ARRAY\n";
                output_var_names.push_back("OUTPUT_VAR_3");
                output_var_types.push_back("double");
                output_var_units.push_back("m");
                output_var_locations.push_back("node");
                output_var_item_count.push_back(3); //an array of 3 values
                output_var_grids.push_back(1);
            }
            if( tagged_output_count > 0 ){
                // TAG is set through BMI after construction, so it is a model parameter rather
                // than an input: nothing has to provide it, and the framework passes the name
                // to SetValue untouched.
                this->instance_tag = std::make_unique<double>(0);
                model_var_names.push_back("TAG");
                model_var_types.push_back("double");
                model_var_units.push_back("m");  // agrees with OUTPUT_TAG_n; see there
                model_var_locations.push_back("node");
                model_var_item_count.push_back(1);
                model_var_grids.push_back(1);

                // Only the variable half is known here: TAG is set through BMI after this
                // model is initialized, so a value read before the first update names which
                // output it came from and reports instance zero. run() fills in the rest.
                this->output_tags = std::make_unique<double[]>(tagged_output_count);
                for (int n = 1; n <= tagged_output_count; ++n) {
                    this->output_tags.get()[n - 1] = n;
                    output_var_names.push_back("OUTPUT_TAG_" + std::to_string(n));
                    output_var_types.push_back("double");
                    // A tagged value is a label -- which instance produced it, and which of
                    // its outputs -- so its unit is arbitrary, but it must AGREE with the unit
                    // of every parameter a case transfers one into: the framework converts a
                    // parameter into the units the taking model declares.
                    // @see model_var_units, TAG
                    output_var_units.push_back("m");
                    output_var_locations.push_back("node");
                    output_var_item_count.push_back(1);
                    output_var_grids.push_back(1);
                }
            }
            if( use_model_params ){
                this->output_var_4 = std::make_unique<double>(0);
                this->output_var_5 = std::make_unique<double>(1);
                this->model_var_1  = std::make_unique<double>(1);
                this->model_var_2 = std::make_unique<double>(2);
                this->model_var_whole = std::make_unique<int>(0);
                std::cout<<"USING MODEL PARAMS\n";
                output_var_names.push_back("OUTPUT_VAR_4");
                output_var_types.push_back("double");
                output_var_units.push_back("m");
                output_var_locations.push_back("node");
                output_var_item_count.push_back(1);
                output_var_grids.push_back(1);

                // MODEL_VAR_2 and the output echoing it are declared in millimetres where
                // MODEL_VAR_1 and its echo are in metres, so this model offers one pair of
                // convertible units for a case about a value moved between two models that
                // measure the same quantity differently.
                output_var_names.push_back("OUTPUT_VAR_5");
                output_var_types.push_back("double");
                output_var_units.push_back("mm");
                output_var_locations.push_back("node");
                output_var_item_count.push_back(1);
                output_var_grids.push_back(1);

                // MODEL_VAR_WHOLE measures the same quantity as MODEL_VAR_1 and in the
                // same units, and holds it as an INTEGER. A value moved into it from the
                // millimetre pair is the one shape that cannot arrive as it stands: 5000 mm
                // is 5 m and keeps, 5001 mm is 5.001 m and does not.
                this->model_var_names = { "MODEL_VAR_1", "MODEL_VAR_2", "MODEL_VAR_WHOLE" };
                this->model_var_types = { "double", "double", "int" };
                this->model_var_units = { "m", "mm", "m" };
                this->model_var_locations = { "node", "node", "node" };
                this->model_var_item_count = { 1, 1, 1 };
                this->model_var_grids = { 1, 1, 1 };
            }
        }
        //flags for conditional use of input/output var 3
        bool use_input_array, use_output_array, use_model_params;
        /** Whether ECHO_VAR_3 is declared, echoing INPUT_VAR_3 unchanged. */
        bool echo_input_array = false;
        /**
         * Whether GRID_VAR_1 and the `grid_1_shape` that sizes it are declared.
         *
         * Behind a flag because GRID_VAR_1 is an INPUT, and ngen resolves every input a model
         * declares to a provider or refuses the run -- so a model always declaring it would
         * oblige every configuration to map it, including the ones with nothing to do with
         * grids. Nothing to do with the grid being unsized: @ref size_grid_1 gives it storage
         * from the default shape, and a case wanting none asks for a shape of no extent.
         */
        bool use_grid_var = false;
        /** Grid 1's extents. Rank is fixed at 2; `grid_1_shape` resizes it. */
        int grid_1_shape[2] = {2, 3};
        /** GRID_VAR_1's storage, sized to @ref grid_1_shape. @see size_grid_1 */
        std::unique_ptr<double[]> grid_var_1 = nullptr;
        /**
         * Which instance of this model this one is, set through BMI as the `TAG` parameter.
         *
         * Names the instance in every tagged value this model produces, so two instances are
         * told apart without renaming anything. Zero until something sets it. @see TAG_STRIDE
         */
        std::unique_ptr<double> instance_tag;

        /**
         * Recompute the tagged outputs from the current tag.
         *
         * Called from run(), and from SetValue when the tag itself is set -- so a derived
         * value is never left stale behind the thing it derives from.
         */
        void recompute_tags();
        /** How many OUTPUT_TAG_n this instance declares; zero declares none. */
        int tagged_output_count = 0;
        /** Indexed by n-1; null unless @ref tagged_output_count is set. */
        std::unique_ptr<double[]> output_tags;
   
        std::vector<std::string> input_var_names = { "INPUT_VAR_1", "INPUT_VAR_2" };
        std::vector<std::string> output_var_names = { "OUTPUT_VAR_1", "OUTPUT_VAR_2"};
        std::vector<std::string> model_var_names = {};
        std::vector<std::string> input_var_types = { "double", "double" };
        std::vector<std::string> output_var_types = { "double", "double" };
        std::vector<std::string> model_var_types = {};
        std::vector<std::string> input_var_units = { "mm/s", "Pa" };
        // Two names, two units. GetVarUnits indexes these in step with output_var_names, so
        // every later push has to add to both.
        std::vector<std::string> output_var_units = { "mm/s", "m/s" };
        std::vector<std::string> model_var_units = {};
        std::vector<std::string> input_var_locations = { "node", "node" };
        std::vector<std::string> output_var_locations = { "node", "node" };
        std::vector<std::string> model_var_locations = {};

        std::vector<std::string> mass_balance_var_names = { NGEN_MASS_IN, NGEN_MASS_OUT, NGEN_MASS_STORED, NGEN_MASS_LEAKED};
        std::vector<std::string> mass_balance_var_types = { "double", "double", "double", "double"};
        std::vector<std::string> mass_balance_var_units = { "m", "m", "m", "m" };
        std::vector<std::string> mass_balance_var_locations = { "node", "node", "node", "node"};

        // Serialization protocol variables — queryable by name but not advertised via GetInputVarNames/GetOutputVarNames.
        // Location and grid metadata are intentionally absent: the reserved
        // protocol variables have no spatial semantics, and the protocol
        // never queries either. `GetVarLocation` / `GetVarGrid` are left
        // to throw for these names — reaching for them indicates a caller
        // bug, not a model deficiency.
        std::vector<std::string> serialization_var_names = { NGEN_SERIALIZATION_CREATE, NGEN_SERIALIZATION_FREE, NGEN_SERIALIZATION_SIZE, NGEN_SERIALIZATION_STATE };
        std::vector<std::string> serialization_var_types = { "int", "int", "int64", "char" };
        std::vector<std::string> serialization_var_units = { "ngen::trigger", "ngen::trigger", "bytes", "ngen::opaque" };

        std::vector<int> input_var_item_count = { 1, 1 };
        std::vector<int> output_var_item_count = { 1, 1 };
        std::vector<int> model_var_item_count = {};
        std::vector<int> input_var_grids = { 1, 1 };
        std::vector<int> output_var_grids = { 1, 1 };
        std::vector<int> model_var_grids = {};

        std::map<std::string,int> type_sizes = {
            {BMI_TYPE_NAME_DOUBLE, sizeof(double)},
            {BMI_TYPE_NAME_FLOAT, sizeof(float)},
            {BMI_TYPE_NAME_INT, sizeof(int)},
            {BMI_TYPE_NAME_SHORT, sizeof(short)},
            {BMI_TYPE_NAME_LONG, sizeof(long)},
            {"int64", sizeof(int64_t)},
            {"char", sizeof(char)}
        };

        // ***********************************************************
        // ***************** Non-dynamic allocations *****************
        // ***********************************************************

        // Epoch-based start time (BMI start time is considered 0.0)
        long epoch_start_time = 0.0;
        int num_time_steps = 0;
        double current_model_time = 0.0;
        double model_end_time = 0.0;
        int time_step_size = DEFAULT_TIME_STEP_SIZE;

        // ***********************************************************
        // ******************* Dynamic allocations *******************
        // ***********************************************************
        std::unique_ptr<double> input_var_1 = nullptr;
        std::unique_ptr<double> input_var_2 = nullptr;
        std::unique_ptr<double> output_var_1 = nullptr;
        std::unique_ptr<double> output_var_2 = nullptr;

        //Variables for testing array in/out
        std::unique_ptr<double[]> input_var_3 = nullptr;
        /**
         * A model parameter of several items, which every instance of this model declares.
         *
         * Set through BMI from a `model_params` entry, as TAG is, and like TAG it is in
         * neither variable list: a parameter is what a model takes but neither reads from the
         * framework each step nor publishes. Nothing reads it back out of the model, so it
         * stays exactly what it was set to, which is what makes it worth asking about.
         */
        std::unique_ptr<double[]> param_array;
        /** What INPUT_VAR_3 was fed, echoed unchanged. @see use_input_array */
        std::unique_ptr<double[]> echo_var_3 = nullptr;
        std::unique_ptr<double[]> output_var_3 = nullptr;

        // Variables for testing model params
        std::unique_ptr<double> output_var_4 = nullptr;
        std::unique_ptr<double> output_var_5 = nullptr;
        std::unique_ptr<double> model_var_1 = nullptr;
        std::unique_ptr<double> model_var_2 = nullptr;
        /** Held as an integer, in the same units as @ref model_var_1. @see model_var_names */
        std::unique_ptr<int> model_var_whole = nullptr;

        double mass_stored = 0.0;
        double mass_leaked = 0.0;

        // Serialization support. The create/free trigger variables
        // have no backing storage — they are action signals with no
        // stored value; the SetValue dispatch short-circuits to the
        // respective helper without touching any field, and
        // GetValuePtr deliberately does not handle them.
        std::vector<char> serialized_state_;
        int64_t serialized_size_var = 0;

        // Used to verify that declaring SIZE as int32_t
        // (itemsize/nbytes = 4) still round-trips values up to
        // INT32_MAX correctly through the framework's int64_t slot.
        int32_t serialized_size_32bit_var = 0;

        // Total byte length of the serialized layout: a visitor pass
        // whose operation copies nothing and reports each field's size.
        size_t serialized_state_bytes() {
            return visit_serialization_fields([](const auto* data) { return sizeof(*data); });
        }

        // Single source of truth for the model's serialized field layout.
        // Save (append), restore (read) and size invoke this with a
        // matching operation, so a new field added to the list appears on
        // every path automatically. Each operation takes a pointer to one
        // field and returns the bytes it handled; the visitor returns
        // their sum.
        template <typename Op>
        size_t visit_serialization_fields(Op op) {
            size_t total = 0;
            total += op(&current_model_time);
            total += op(input_var_1.get());
            total += op(input_var_2.get());
            total += op(output_var_1.get());
            total += op(output_var_2.get());
            return total;
        }

        void create_serialization();
        void free_serialization();
        void deserialize_state(const char* data, int64_t size);

        /**
        * Read the BMI initialization config file and use its contents to set the state of the model.
        *
        * @param config_file The path to the config file.
        * @param model Pointer to the model struct instance.
        * @return The BMI return code indicating success or failure as appopriate.
        */
        void read_init_config(std::string config_file);

        /**
         * Read number of lines in file and max line length, returning -1 if it does not exist or could not be read.
         *
         * @param file_name The name of the file to open and read.
         * @param line_count A pointer to a location in which to write the value for the number of lines in the file.
         * @param max_line_length A pointer to a location in which to write the value of the max line length for the file.
         * @return 0 if successful or -1 otherwise.
         */
        void read_file_line_counts(std::string file_name, int* line_count, int* max_line_length);

        /**
         * Run this model into the future.
         *
         * @param model The model struct instance.
         * @param dt The number of seconds into the future to advance the model.
         * @return 0 if successful or 1 otherwise.
         */
        void run(long dt);

};

extern "C"
{
    /**
    * Construct this BMI instance as a normal C++ object, to be returned to the framework.
    *
    * @return A pointer to the newly allocated instance.
    */
	TestBmiCpp *bmi_model_create()
	{
		return new TestBmiCpp();
	}

    /**
     * @brief Destroy/free an instance created with @see bmi_model_create
     * 
     * @param ptr 
     */
	void bmi_model_destroy(TestBmiCpp *ptr)
	{
		delete ptr;
	}
}

#endif //TEST_BMI_CPP_H
