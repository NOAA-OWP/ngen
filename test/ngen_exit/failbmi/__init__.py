"""Python BMI model that can fail on purpose, for testing how the ngen executable exits.

It extends the test_bmi_py model (extern/test_bmi_py), and reports to stderr when ngen
finalizes it and when the Python interpreter runs its atexit handlers, so a test can check
the shutdown order.

Environment variables:
    FAILBMI_WHERE       none (default), init or update: where to raise an error
    FAILBMI_RANK        all (default) or an MPI rank: which processes raise it
    FAILBMI_STEP        with FAILBMI_WHERE=update, the update call that raises it (default 1)
    FAILBMI_ATEXIT_MPI  1 to have the atexit handler do an MPI barrier and allreduce with mpi4py
"""
import atexit
import os
import sys

from test_bmi_py.bmi_model import bmi_model


def _env_rank():
    for name in ("OMPI_COMM_WORLD_RANK", "PMIX_RANK", "PMI_RANK"):
        value = os.environ.get(name)
        if value is not None:
            return int(value)
    return 0


RANK = _env_rank()
ATEXIT_MPI = os.environ.get("FAILBMI_ATEXIT_MPI", "0") == "1"

if ATEXIT_MPI:
    from mpi4py import MPI


def _report(message):
    sys.stderr.write(f"[failbmi] {message}\n")
    sys.stderr.flush()


def _at_exit():
    _report(f"atexit handler ran on rank {RANK}")
    if ATEXIT_MPI:
        comm = MPI.COMM_WORLD
        _report(f"atexit on rank {RANK} entering MPI barrier")
        comm.Barrier()
        total = comm.allreduce(1)
        _report(f"atexit on rank {RANK} finished MPI allreduce over {total} ranks; "
                f"MPI finalized={MPI.Is_finalized()}")


atexit.register(_at_exit)


def _should_fail(where):
    if os.environ.get("FAILBMI_WHERE", "none") != where:
        return False
    rank = os.environ.get("FAILBMI_RANK", "all")
    return rank == "all" or int(rank) == RANK


class FailBmi(bmi_model):
    _updates = 0

    def get_input_var_names(self):
        return ['INPUT_VAR_1', 'INPUT_VAR_2']

    def get_input_item_count(self):
        return 2

    def initialize(self, config_file=None):
        if _should_fail("init"):
            raise RuntimeError(f"failbmi: deliberate failure in initialize on rank {RANK}")
        super().initialize(config_file)
        import numpy as np
        self._values['GRID_VAR_1'] = np.zeros((2, 3))

    def update(self):
        self._updates += 1
        if _should_fail("update") and self._updates >= int(os.environ.get("FAILBMI_STEP", "1")):
            raise RuntimeError(f"failbmi: deliberate failure in update {self._updates} on rank {RANK}")
        return super().update()

    def finalize(self):
        _report(f"finalize called on rank {RANK}")
        return super().finalize()
