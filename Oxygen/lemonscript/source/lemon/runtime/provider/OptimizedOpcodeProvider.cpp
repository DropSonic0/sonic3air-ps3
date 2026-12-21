/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "lemon/pch.h"
#include "lemon/runtime/provider/OptimizedOpcodeProvider.h"
#include "lemon/runtime/RuntimeFunction.h"
#include "lemon/runtime/RuntimeOpcodeContext.h"
#include "lemon/runtime/OpcodeExecUtils.h"
#include "lemon/program/Program.h"

#if defined(RMX_PLATFORM_PS3)
#include "lemon/program/OpcodeHelper.h"
#endif

namespace lemon
{

	#define SELECT_EXEC_FUNC_BY_DATATYPE(_function_, _datatype_) \
	{ \
		switch (_datatype_) \
		{ \
			case BaseType::INT_8:		runtimeOpcode.mExecFunc = &_function_<int8>;	break; \
			case BaseType::INT_16:		runtimeOpcode.mExecFunc = &_function_<int16>;	break; \
			case BaseType::INT_32:		runtimeOpcode.mExecFunc = &_function_<int32>;	break; \
			case BaseType::INT_64:		runtimeOpcode.mExecFunc = &_function_<int64>;	break; \
			case BaseType::UINT_8:		runtimeOpcode.mExecFunc = &_function_<uint8>;	break; \
			case BaseType::UINT_16:		runtimeOpcode.mExecFunc = &_function_<uint16>;	break; \
			case BaseType::UINT_32:		runtimeOpcode.mExecFunc = &_function_<uint32>;	break; \
			case BaseType::UINT_64:		runtimeOpcode.mExecFunc = &_function_<uint64>;	break; \
			case BaseType::INT_CONST:	runtimeOpcode.mExecFunc = &_function_<uint64>;	break; \
			case BaseType::FLOAT:		runtimeOpcode.mExecFunc = &_function_<float>;	break; \
			case BaseType::DOUBLE:		runtimeOpcode.mExecFunc = &_function_<double>;	break; \
			default: \
				RMX_ERROR("Invalid opcode data type", ); \
		} \
	}

	#define SELECT_EXEC_FUNC_BY_DATATYPE_INT(_function_, _datatype_) \
	{ \
		switch (_datatype_) \
		{ \
			case BaseType::INT_8:		runtimeOpcode.mExecFunc = &_function_<int8>;	break; \
			case BaseType::INT_16:		runtimeOpcode.mExecFunc = &_function_<int16>;	break; \
			case BaseType::INT_32:		runtimeOpcode.mExecFunc = &_function_<int32>;	break; \
			case BaseType::INT_64:		runtimeOpcode.mExecFunc = &_function_<int64>;	break; \
			case BaseType::UINT_8:		runtimeOpcode.mExecFunc = &_function_<uint8>;	break; \
			case BaseType::UINT_16:		runtimeOpcode.mExecFunc = &_function_<uint16>;	break; \
			case BaseType::UINT_32:		runtimeOpcode.mExecFunc = &_function_<uint32>;	break; \
			case BaseType::UINT_64:		runtimeOpcode.mExecFunc = &_function_<uint64>;	break; \
			case BaseType::INT_CONST:	runtimeOpcode.mExecFunc = &_function_<uint64>;	break; \
			default: \
				RMX_ERROR("Invalid opcode data type", ); \
		} \
	}


	class OptimizedOpcodeExec
	{
	public:
		static void exec_OPT_SET_VARIABLE_VALUE_LOCAL_DISCARD(const RuntimeOpcodeContext context)
		{
			--context.mControlFlow->mValueStackPtr;
			const int64 value = *context.mControlFlow->mValueStackPtr;
			const uint32 variableOffset = context.getParameter<uint32>();
			context.writeLocalVariable<int64>(variableOffset, value);
		}

		static void exec_OPT_SET_VARIABLE_VALUE_USER_DISCARD(const RuntimeOpcodeContext context)
		{
			const uint32 variableId = context.getParameter<uint32>();
			UserDefinedVariable& variable = context.mControlFlow->getProgram().getGlobalVariableByID(variableId).as<UserDefinedVariable>();
			variable.mSetter(*context.mControlFlow);	// This is supposed to read the value to set from the value stack (but also leave it there)
			--context.mControlFlow->mValueStackPtr;
		}

		template<typename T>
		static void exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD(const RuntimeOpcodeContext context)
		{
			--context.mControlFlow->mValueStackPtr;
			const int64 value = *context.mControlFlow->mValueStackPtr;
			T* pointer = context.mOpcode->getParameter<T*>();
			*pointer = (T)value;
		}

		template<typename T>
		static void exec_OPT_WRITE_MEMORY_DISCARD(const RuntimeOpcodeContext context)
		{
			context.mControlFlow->mValueStackPtr -= 2;
			const uint64 address = *(context.mControlFlow->mValueStackPtr);
			OpcodeExecUtils::writeMemory<T>(*context.mControlFlow, address, (T)(*(context.mControlFlow->mValueStackPtr+1)));
		}

		template<typename T>
		static void exec_OPT_READ_MEMORY_FIXED_ADDR(const RuntimeOpcodeContext context)
		{
			const uint64 address = context.getParameter<uint64>();
			*context.mControlFlow->mValueStackPtr = OpcodeExecUtils::readMemory<T>(*context.mControlFlow, address);
			++context.mControlFlow->mValueStackPtr;
		}

		template<typename T>
		static void exec_OPT_READ_MEMORY_FIXED_ADDR_DIRECT(const RuntimeOpcodeContext context)
		{
			const uint8* pointer = context.getParameter<uint8*>();
			*context.mControlFlow->mValueStackPtr = *(T*)pointer;
			++context.mControlFlow->mValueStackPtr;
		}

		template<typename T>
		static void exec_OPT_READ_MEMORY_FIXED_ADDR_DIRECT_SWAP(const RuntimeOpcodeContext context)
		{
			const uint8* pointer = context.getParameter<uint8*>();
			*context.mControlFlow->mValueStackPtr = rmx::swapBytes(*(T*)pointer);
			++context.mControlFlow->mValueStackPtr;
		}

		// Currently unused
	/*
		template<typename T>
		static void exec_OPT_WRITE_MEMORY_FIXED_ADDR(const RuntimeOpcodeContext context)
		{
			const uint64 address = context.getParameter<uint64>();
			OpcodeExecUtils::writeMemory<T>(*context.mControlFlow, address, (T)(*(context.mControlFlow->mValueStackPtr-1)));
		}

		template<typename T>
		static void exec_OPT_WRITE_MEMORY_FIXED_ADDR_DIRECT(const RuntimeOpcodeContext context)
		{
			uint8* pointer = context.getParameter<uint8*>();
			*(T*)pointer = (T)(*(context.mControlFlow->mValueStackPtr-1));
		}

		template<typename T>
		static void exec_OPT_WRITE_MEMORY_FIXED_ADDR_DIRECT_SWAP(const RuntimeOpcodeContext context)
		{
			uint8* pointer = context.getParameter<uint8*>();
			*(T*)pointer = rmx::swapBytes((T)(*(context.mControlFlow->mValueStackPtr-1)));
		}
	*/

		template<typename T>
		static void exec_OPT_ADD_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) + context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) + context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_SUB_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) - context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) - context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_MUL_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) * context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) * context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_DIV_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, OpcodeExecUtils::safeDivide(context.readValueStack<T>(-1), context.mOpcode->getParameter<T>()));
#else
			context.writeValueStack<T>(-1, OpcodeExecUtils::safeDivide(context.readValueStack<T>(-1), context.mOpcode->getIntParameter<T>()));
#endif
		}

		template<typename T>
		static void exec_OPT_MOD_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, OpcodeExecUtils::safeModulo(context.readValueStack<T>(-1), context.mOpcode->getParameter<T>()));
#else
			context.writeValueStack<T>(-1, OpcodeExecUtils::safeModulo(context.readValueStack<T>(-1), context.mOpcode->getIntParameter<T>()));
#endif
		}

		template<typename T>
		static void exec_OPT_AND_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) & context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) & context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_OR_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) | context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) | context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_XOR_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) ^ context.mOpcode->getParameter<T>());
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) ^ context.mOpcode->getIntParameter<T>());
#endif
		}

		template<typename T>
		static void exec_OPT_SHL_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) << (context.mOpcode->getParameter<T>() & (sizeof(T) * 8 - 1)));
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) << (context.mOpcode->getIntParameter<T>() & (sizeof(T)* 8 - 1)));
#endif
		}

		template<typename T>
		static void exec_OPT_SHR_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) >> (context.mOpcode->getParameter<T>() & (sizeof(T) * 8 - 1)));
#else
			context.writeValueStack<T>(-1, context.readValueStack<T>(-1) >> (context.mOpcode->getIntParameter<T>() & (sizeof(T)* 8 - 1)));
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_EQ_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) == context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) == context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_NEQ_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) != context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) != context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_LT_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) < context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) < context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_LE_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) <= context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) <= context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_GT_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) > context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) > context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_CMP_GE_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) >= context.mOpcode->getParameter<T>()) ? 1 : 0);
#else
			context.writeValueStack<uint64>(-1, (context.readValueStack<T>(-1) >= context.mOpcode->getIntParameter<T>()) ? 1 : 0);
#endif
		}

		template<typename T>
		static void exec_OPT_EXTERNAL_ADD_CONSTANT(const RuntimeOpcodeContext context)
		{
#if !defined(RMX_PLATFORM_PS3)
			context.writeValueStack<T>(0, *context.mOpcode->getParameter<T*>() + context.mOpcode->getParameter<T>(8));
#else
			context.writeValueStack<T>(0, *context.mOpcode->getParameter<T*>() + context.mOpcode->getIntParameter<T>(8));
#endif
			++context.mControlFlow->mValueStackPtr;
		}
	};

#if defined(RMX_PLATFORM_PS3)
#define LEMON_FUSE_LOCALS 1

	template<typename T> struct FusedOpAdd { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a + b; } };
	template<typename T> struct FusedOpSub { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a - b; } };
	template<typename T> struct FusedOpMul { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a * b; } };
	template<typename T> struct FusedOpDiv { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return OpcodeExecUtils::safeDivide(a, b); } };
	template<typename T> struct FusedOpMod { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return OpcodeExecUtils::safeModulo(a, b); } };
	template<typename T> struct FusedOpAnd { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a & b; } };
	template<typename T> struct FusedOpOr  { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a | b; } };
	template<typename T> struct FusedOpXor { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a ^ b; } };
	template<typename T> struct FusedOpShl { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a << (b & (sizeof(T)* 8 - 1)); } };
	template<typename T> struct FusedOpShr { typedef T Result; static FORCE_INLINE T apply(T a, T b) { return a >> (b & (sizeof(T)* 8 - 1)); } };
	template<typename T> struct FusedCmpEq  { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a == b) ? 1 : 0; } };
	template<typename T> struct FusedCmpNeq { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a != b) ? 1 : 0; } };
	template<typename T> struct FusedCmpLt  { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a <  b) ? 1 : 0; } };
	template<typename T> struct FusedCmpLe  { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a <= b) ? 1 : 0; } };
	template<typename T> struct FusedCmpGt  { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a >  b) ? 1 : 0; } };
	template<typename T> struct FusedCmpGe  { typedef uint64 Result; static FORCE_INLINE uint64 apply(T a, T b) { return (a >= b) ? 1 : 0; } };

	class FusedLocalExec
	{
	public:
		template<typename T>
		FORCE_INLINE static T readLocalAs(const RuntimeOpcodeContext& context, size_t parameterOffset)
		{
			return BaseTypeConversion::convert<uint64, T>((uint64)context.readLocalVariable<int64>((size_t)context.getParameter<uint32>(parameterOffset)));
		}

		template<typename R>
		FORCE_INLINE static void writeLocalFromResult(const RuntimeOpcodeContext& context, size_t parameterOffset, R result)
		{
			const uint64 stackValue = BaseTypeConversion::convert<R, uint64>(result);
			context.writeLocalVariable<int64>((size_t)context.getParameter<uint32>(parameterOffset), (int64)stackValue);
		}

		template<typename T, typename Op>
		static void exec_LOCAL_OP_CONST(const RuntimeOpcodeContext context)
		{
			const T a = readLocalAs<T>(context, 0);
			const T b = context.mOpcode->getIntParameter<T>(8);
			context.writeValueStack<typename Op::Result>(0, Op::apply(a, b));
			context.moveValueStack(1);
		}

		template<typename T, typename Op>
		static void exec_LOCAL_OP_CONST_STORE(const RuntimeOpcodeContext context)
		{
			const T a = readLocalAs<T>(context, 0);
			const T b = context.mOpcode->getIntParameter<T>(8);
			writeLocalFromResult<typename Op::Result>(context, 4, Op::apply(a, b));
		}

		template<typename T, typename Op>
		static void exec_LOCAL_OP_LOCAL(const RuntimeOpcodeContext context)
		{
			const T a = readLocalAs<T>(context, 0);
			const T b = readLocalAs<T>(context, 4);
			context.writeValueStack<typename Op::Result>(0, Op::apply(a, b));
			context.moveValueStack(1);
		}

		template<typename T, typename Op>
		static void exec_LOCAL_OP_LOCAL_STORE(const RuntimeOpcodeContext context)
		{
			const T a = readLocalAs<T>(context, 0);
			const T b = readLocalAs<T>(context, 4);
			writeLocalFromResult<typename Op::Result>(context, 8, Op::apply(a, b));
		}

		template<typename S, typename T>
		static void exec_LOCAL_CAST(const RuntimeOpcodeContext context)
		{
			const S value = readLocalAs<S>(context, 0);
			context.writeValueStack<T>(0, static_cast<T>(value));
			context.moveValueStack(1);
		}

		template<typename S, typename T>
		static void exec_LOCAL_CAST_STORE(const RuntimeOpcodeContext context)
		{
			const S value = readLocalAs<S>(context, 0);
			writeLocalFromResult<T>(context, 4, static_cast<T>(value));
		}
	};

	typedef void(*FusedExecFunc)(const RuntimeOpcodeContext);

#define FUSED_SELECT_ALL(_function_, _op_, _datatype_) \
	switch (_datatype_) \
	{ \
	case BaseType::INT_8:		execFunc = &FusedLocalExec::_function_<int8, _op_<int8> >;	break; \
	case BaseType::INT_16:		execFunc = &FusedLocalExec::_function_<int16, _op_<int16> >;	break; \
	case BaseType::INT_32:		execFunc = &FusedLocalExec::_function_<int32, _op_<int32> >;	break; \
	case BaseType::INT_64:		execFunc = &FusedLocalExec::_function_<int64, _op_<int64> >;	break; \
	case BaseType::UINT_8:		execFunc = &FusedLocalExec::_function_<uint8, _op_<uint8> >;	break; \
	case BaseType::UINT_16:		execFunc = &FusedLocalExec::_function_<uint16, _op_<uint16> >;	break; \
	case BaseType::UINT_32:		execFunc = &FusedLocalExec::_function_<uint32, _op_<uint32> >;	break; \
	case BaseType::UINT_64:		execFunc = &FusedLocalExec::_function_<uint64, _op_<uint64> >;	break; \
	case BaseType::INT_CONST:	execFunc = &FusedLocalExec::_function_<uint64, _op_<uint64> >;	break; \
	case BaseType::FLOAT:		execFunc = &FusedLocalExec::_function_<float, _op_<float> >;	break; \
	case BaseType::DOUBLE:		execFunc = &FusedLocalExec::_function_<double, _op_<double> >;	break; \
	default: break; \
	}

#define FUSED_SELECT_INT(_function_, _op_, _datatype_) \
	switch (_datatype_) \
	{ \
	case BaseType::INT_8:		execFunc = &FusedLocalExec::_function_<int8, _op_<int8> >;	break; \
	case BaseType::INT_16:		execFunc = &FusedLocalExec::_function_<int16, _op_<int16> >;	break; \
	case BaseType::INT_32:		execFunc = &FusedLocalExec::_function_<int32, _op_<int32> >;	break; \
	case BaseType::INT_64:		execFunc = &FusedLocalExec::_function_<int64, _op_<int64> >;	break; \
	case BaseType::UINT_8:		execFunc = &FusedLocalExec::_function_<uint8, _op_<uint8> >;	break; \
	case BaseType::UINT_16:		execFunc = &FusedLocalExec::_function_<uint16, _op_<uint16> >;	break; \
	case BaseType::UINT_32:		execFunc = &FusedLocalExec::_function_<uint32, _op_<uint32> >;	break; \
	case BaseType::UINT_64:		execFunc = &FusedLocalExec::_function_<uint64, _op_<uint64> >;	break; \
	case BaseType::INT_CONST:	execFunc = &FusedLocalExec::_function_<uint64, _op_<uint64> >;	break; \
	default: break; \
	}

#define FUSED_SELECT_BINARY(_function_, _optype_, _datatype_) \
	switch (_optype_) \
	{ \
	case Opcode::Type::ARITHM_ADD:	FUSED_SELECT_ALL(_function_, FusedOpAdd, _datatype_)	break; \
	case Opcode::Type::ARITHM_SUB:	FUSED_SELECT_ALL(_function_, FusedOpSub, _datatype_)	break; \
	case Opcode::Type::ARITHM_MUL:	FUSED_SELECT_ALL(_function_, FusedOpMul, _datatype_)	break; \
	case Opcode::Type::ARITHM_DIV:	FUSED_SELECT_ALL(_function_, FusedOpDiv, _datatype_)	break; \
	case Opcode::Type::ARITHM_MOD:	FUSED_SELECT_ALL(_function_, FusedOpMod, _datatype_)	break; \
	case Opcode::Type::ARITHM_AND:	FUSED_SELECT_INT(_function_, FusedOpAnd, _datatype_)	break; \
	case Opcode::Type::ARITHM_OR:	FUSED_SELECT_INT(_function_, FusedOpOr, _datatype_)	break; \
	case Opcode::Type::ARITHM_XOR:	FUSED_SELECT_INT(_function_, FusedOpXor, _datatype_)	break; \
	case Opcode::Type::ARITHM_SHL:	FUSED_SELECT_INT(_function_, FusedOpShl, _datatype_)	break; \
	case Opcode::Type::ARITHM_SHR:	FUSED_SELECT_INT(_function_, FusedOpShr, _datatype_)	break; \
	case Opcode::Type::COMPARE_EQ:	FUSED_SELECT_ALL(_function_, FusedCmpEq, _datatype_)	break; \
	case Opcode::Type::COMPARE_NEQ:	FUSED_SELECT_ALL(_function_, FusedCmpNeq, _datatype_)	break; \
	case Opcode::Type::COMPARE_LT:	FUSED_SELECT_ALL(_function_, FusedCmpLt, _datatype_)	break; \
	case Opcode::Type::COMPARE_LE:	FUSED_SELECT_ALL(_function_, FusedCmpLe, _datatype_)	break; \
	case Opcode::Type::COMPARE_GT:	FUSED_SELECT_ALL(_function_, FusedCmpGt, _datatype_)	break; \
	case Opcode::Type::COMPARE_GE:	FUSED_SELECT_ALL(_function_, FusedCmpGe, _datatype_)	break; \
	default: break; \
	}

#define FUSED_SELECT_CAST(_function_, _casttype_) \
	switch (_casttype_) \
	{ \
	case BaseCastType::INT_16_TO_8:		execFunc = &FusedLocalExec::_function_<uint16, uint8>;		break; \
	case BaseCastType::INT_32_TO_8:		execFunc = &FusedLocalExec::_function_<uint32, uint8>;		break; \
	case BaseCastType::INT_64_TO_8:		execFunc = &FusedLocalExec::_function_<uint64, uint8>;		break; \
	case BaseCastType::INT_32_TO_16:	execFunc = &FusedLocalExec::_function_<uint32, uint16>;		break; \
	case BaseCastType::INT_64_TO_16:	execFunc = &FusedLocalExec::_function_<uint64, uint16>;		break; \
	case BaseCastType::INT_64_TO_32:	execFunc = &FusedLocalExec::_function_<uint64, uint32>;		break; \
	case BaseCastType::UINT_8_TO_16:	execFunc = &FusedLocalExec::_function_<uint8, uint16>;		break; \
	case BaseCastType::UINT_8_TO_32:	execFunc = &FusedLocalExec::_function_<uint8, uint32>;		break; \
	case BaseCastType::UINT_8_TO_64:	execFunc = &FusedLocalExec::_function_<uint8, uint64>;		break; \
	case BaseCastType::UINT_16_TO_32:	execFunc = &FusedLocalExec::_function_<uint16, uint32>;		break; \
	case BaseCastType::UINT_16_TO_64:	execFunc = &FusedLocalExec::_function_<uint16, uint64>;		break; \
	case BaseCastType::UINT_32_TO_64:	execFunc = &FusedLocalExec::_function_<uint32, uint64>;		break; \
	case BaseCastType::SINT_8_TO_16:	execFunc = &FusedLocalExec::_function_<int8, int16>;		break; \
	case BaseCastType::SINT_8_TO_32:	execFunc = &FusedLocalExec::_function_<int8, int32>;		break; \
	case BaseCastType::SINT_8_TO_64:	execFunc = &FusedLocalExec::_function_<int8, int64>;		break; \
	case BaseCastType::SINT_16_TO_32:	execFunc = &FusedLocalExec::_function_<int16, int32>;		break; \
	case BaseCastType::SINT_16_TO_64:	execFunc = &FusedLocalExec::_function_<int16, int64>;		break; \
	case BaseCastType::SINT_32_TO_64:	execFunc = &FusedLocalExec::_function_<int32, int64>;		break; \
	case BaseCastType::UINT_8_TO_FLOAT:		execFunc = &FusedLocalExec::_function_<uint8, float>;	break; \
	case BaseCastType::UINT_16_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<uint16, float>;	break; \
	case BaseCastType::UINT_32_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<uint32, float>;	break; \
	case BaseCastType::UINT_64_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<uint64, float>;	break; \
	case BaseCastType::SINT_8_TO_FLOAT:		execFunc = &FusedLocalExec::_function_<int8, float>;	break; \
	case BaseCastType::SINT_16_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<int16, float>;	break; \
	case BaseCastType::SINT_32_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<int32, float>;	break; \
	case BaseCastType::SINT_64_TO_FLOAT:	execFunc = &FusedLocalExec::_function_<int64, float>;	break; \
	case BaseCastType::UINT_8_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<uint8, double>;	break; \
	case BaseCastType::UINT_16_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<uint16, double>;	break; \
	case BaseCastType::UINT_32_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<uint32, double>;	break; \
	case BaseCastType::UINT_64_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<uint64, double>;	break; \
	case BaseCastType::SINT_8_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<int8, double>;	break; \
	case BaseCastType::SINT_16_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<int16, double>;	break; \
	case BaseCastType::SINT_32_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<int32, double>;	break; \
	case BaseCastType::SINT_64_TO_DOUBLE:	execFunc = &FusedLocalExec::_function_<int64, double>;	break; \
	case BaseCastType::FLOAT_TO_UINT_8:		execFunc = &FusedLocalExec::_function_<float, uint8>;	break; \
	case BaseCastType::FLOAT_TO_UINT_16:	execFunc = &FusedLocalExec::_function_<float, uint16>;	break; \
	case BaseCastType::FLOAT_TO_UINT_32:	execFunc = &FusedLocalExec::_function_<float, uint32>;	break; \
	case BaseCastType::FLOAT_TO_UINT_64:	execFunc = &FusedLocalExec::_function_<float, uint64>;	break; \
	case BaseCastType::FLOAT_TO_SINT_8:		execFunc = &FusedLocalExec::_function_<float, int8>;	break; \
	case BaseCastType::FLOAT_TO_SINT_16:	execFunc = &FusedLocalExec::_function_<float, int16>;	break; \
	case BaseCastType::FLOAT_TO_SINT_32:	execFunc = &FusedLocalExec::_function_<float, int32>;	break; \
	case BaseCastType::FLOAT_TO_SINT_64:	execFunc = &FusedLocalExec::_function_<float, int64>;	break; \
	case BaseCastType::DOUBLE_TO_UINT_8:	execFunc = &FusedLocalExec::_function_<double, uint8>;	break; \
	case BaseCastType::DOUBLE_TO_UINT_16:	execFunc = &FusedLocalExec::_function_<double, uint16>;	break; \
	case BaseCastType::DOUBLE_TO_UINT_32:	execFunc = &FusedLocalExec::_function_<double, uint32>;	break; \
	case BaseCastType::DOUBLE_TO_UINT_64:	execFunc = &FusedLocalExec::_function_<double, uint64>;	break; \
	case BaseCastType::DOUBLE_TO_SINT_8:	execFunc = &FusedLocalExec::_function_<double, int8>;	break; \
	case BaseCastType::DOUBLE_TO_SINT_16:	execFunc = &FusedLocalExec::_function_<double, int16>;	break; \
	case BaseCastType::DOUBLE_TO_SINT_32:	execFunc = &FusedLocalExec::_function_<double, int32>;	break; \
	case BaseCastType::DOUBLE_TO_SINT_64:	execFunc = &FusedLocalExec::_function_<double, int64>;	break; \
	case BaseCastType::FLOAT_TO_DOUBLE:		execFunc = &FusedLocalExec::_function_<float, double>;	break; \
	case BaseCastType::DOUBLE_TO_FLOAT:		execFunc = &FusedLocalExec::_function_<double, float>;	break; \
	default: break; \
	}

	static bool isFusedLocalGet(const Opcode& opcode)
	{
		return (opcode.mType == Opcode::Type::GET_VARIABLE_VALUE && (Variable::Type)((uint32)opcode.mParameter >> 28) == Variable::Type::LOCAL);
	}

	static bool isFusedLocalSetDiscard(const Opcode* opcodes)
	{
		return (opcodes[0].mType == Opcode::Type::SET_VARIABLE_VALUE &&
			(Variable::Type)((uint32)opcodes[0].mParameter >> 28) == Variable::Type::LOCAL &&
			opcodes[1].mType == Opcode::Type::MOVE_STACK && opcodes[1].mParameter == -1);
	}

	static bool isFusedBinaryOp(Opcode::Type type)
	{
		return (type >= Opcode::Type::ARITHM_ADD && type <= Opcode::Type::ARITHM_SHR) ||
			(type >= Opcode::Type::COMPARE_EQ && type <= Opcode::Type::COMPARE_GE);
	}

	static uint32 getFusedLocalOffset(const ScriptFunction& function, const Opcode& opcode)
	{
		return (uint32)function.getLocalVariableByID((uint32)opcode.mParameter).getLocalMemoryOffset();
	}

	static bool buildLocalFusion(RuntimeOpcodeBuffer& buffer, const Opcode* opcodes, int numOpcodesAvailable, int& outNumOpcodesConsumed, const ScriptFunction& function)
	{
		if (!isFusedLocalGet(opcodes[0]))
			return false;

		FusedExecFunc execFunc = nullptr;

		if (opcodes[1].mType == Opcode::Type::CAST_VALUE)
		{
			const BaseCastType castType = static_cast<BaseCastType>(opcodes[1].mParameter);
			const bool store = (numOpcodesAvailable >= 4 && isFusedLocalSetDiscard(&opcodes[2]));
			if (store)
			{
				FUSED_SELECT_CAST(exec_LOCAL_CAST_STORE, castType)
			}
			else
			{
				FUSED_SELECT_CAST(exec_LOCAL_CAST, castType)
			}
			if (nullptr == execFunc)
				return false;

			RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
			runtimeOpcode.mExecFunc = execFunc;
			runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[0]), 0);
			if (store)
				runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[2]), 4);
			outNumOpcodesConsumed = store ? 4 : 2;
			return true;
		}

		if (numOpcodesAvailable >= 3 && isFusedBinaryOp(opcodes[2].mType))
		{
			const bool secondIsConstant = (opcodes[1].mType == Opcode::Type::PUSH_CONSTANT);
			const bool secondIsLocal = isFusedLocalGet(opcodes[1]);
			if (!secondIsConstant && !secondIsLocal)
				return false;

			const bool store = (numOpcodesAvailable >= 5 && isFusedLocalSetDiscard(&opcodes[3]));
			const Opcode::Type opType = opcodes[2].mType;
			const BaseType dataType = opcodes[2].mDataType;

			if (secondIsConstant)
			{
				if (store)
				{
					FUSED_SELECT_BINARY(exec_LOCAL_OP_CONST_STORE, opType, dataType)
				}
				else
				{
					FUSED_SELECT_BINARY(exec_LOCAL_OP_CONST, opType, dataType)
				}
			}
			else
			{
				if (store)
				{
					FUSED_SELECT_BINARY(exec_LOCAL_OP_LOCAL_STORE, opType, dataType)
				}
				else
				{
					FUSED_SELECT_BINARY(exec_LOCAL_OP_LOCAL, opType, dataType)
				}
			}
			if (nullptr == execFunc)
				return false;

			RuntimeOpcode& runtimeOpcode = buffer.addOpcode(16);
			runtimeOpcode.mExecFunc = execFunc;
			runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[0]), 0);
			if (secondIsConstant)
			{
				if (store)
					runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[3]), 4);
				runtimeOpcode.setParameter(opcodes[1].mParameter, 8);
			}
			else
			{
				runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[1]), 4);
				if (store)
					runtimeOpcode.setParameter(getFusedLocalOffset(function, opcodes[3]), 8);
			}
			outNumOpcodesConsumed = store ? 5 : 3;
			return true;
		}

		return false;
	}
#endif

	bool OptimizedOpcodeProvider::buildRuntimeOpcodeStatic(RuntimeOpcodeBuffer& buffer, const Opcode* opcodes, int numOpcodesAvailable, int firstOpcodeIndex, int& outNumOpcodesConsumed, const Runtime& runtime, const ScriptFunction& function)
	{
#if defined(RMX_PLATFORM_PS3)
		if (numOpcodesAvailable >= 2 && buildLocalFusion(buffer, opcodes, numOpcodesAvailable, outNumOpcodesConsumed, function))
			return true;
#endif

		if (numOpcodesAvailable >= 2)
		{
			// Merge: Binary operation with an external variable and a constant value
			if (opcodes[0].mType == Opcode::Type::GET_VARIABLE_VALUE && (Variable::Type)((uint32)(opcodes[0].mParameter) >> 28) == Variable::Type::EXTERNAL)
			{
#if !defined(RMX_PLATFORM_PS3)
				if (opcodes[1].mType == Opcode::Type::PUSH_CONSTANT)
#else
				if (numOpcodesAvailable >= 3 && opcodes[1].mType == Opcode::Type::PUSH_CONSTANT)
#endif
				{
					if (opcodes[2].mType == Opcode::Type::ARITHM_ADD && opcodes[2].mDataType == opcodes[0].mDataType)
					{
						RuntimeOpcode& runtimeOpcode = buffer.addOpcode(16);
						SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_EXTERNAL_ADD_CONSTANT, opcodes[0].mDataType);

						const uint32 variableId = (uint32)opcodes[0].mParameter;
						const ExternalVariable& variable = runtime.getProgram().getGlobalVariableByID(variableId).as<ExternalVariable>();
						runtimeOpcode.setParameter(variable.mAccessor());
						runtimeOpcode.setParameter(opcodes[1].mParameter, 8);
						outNumOpcodesConsumed = 3;
						return true;
					}
				}
			}

			// Merge: Binary operation with a constant value
			if (opcodes[0].mType == Opcode::Type::PUSH_CONSTANT)
			{
				if ((opcodes[1].mType >= Opcode::Type::ARITHM_ADD && opcodes[1].mType <= Opcode::Type::ARITHM_SHR) ||
					(opcodes[1].mType >= Opcode::Type::COMPARE_EQ && opcodes[1].mType <= Opcode::Type::COMPARE_GE))
				{
					RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
					switch (opcodes[1].mType)
					{
						case Opcode::Type::ARITHM_ADD:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_ADD_CONSTANT,	 opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_SUB:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_SUB_CONSTANT,	 opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_MUL:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_MUL_CONSTANT,	 opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_DIV:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_DIV_CONSTANT,	 opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_MOD:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_MOD_CONSTANT,	 opcodes[1].mDataType);	break;

						case Opcode::Type::ARITHM_AND:	SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_AND_CONSTANT, opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_OR:	SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_OR_CONSTANT,	 opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_XOR:	SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_XOR_CONSTANT, opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_SHL:	SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_SHL_CONSTANT, opcodes[1].mDataType);	break;
						case Opcode::Type::ARITHM_SHR:	SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_SHR_CONSTANT, opcodes[1].mDataType);	break;

						case Opcode::Type::COMPARE_EQ:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_EQ_CONSTANT,  opcodes[1].mDataType);	break;
						case Opcode::Type::COMPARE_NEQ:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_NEQ_CONSTANT, opcodes[1].mDataType);	break;
						case Opcode::Type::COMPARE_LT:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_LT_CONSTANT,  opcodes[1].mDataType);	break;
						case Opcode::Type::COMPARE_LE:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_LE_CONSTANT,  opcodes[1].mDataType);	break;
						case Opcode::Type::COMPARE_GT:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_GT_CONSTANT,  opcodes[1].mDataType);	break;
						case Opcode::Type::COMPARE_GE:	SELECT_EXEC_FUNC_BY_DATATYPE(OptimizedOpcodeExec::exec_OPT_CMP_GE_CONSTANT,  opcodes[1].mDataType);	break;
						default:
							return false;
					}

					runtimeOpcode.setParameter(opcodes[0].mParameter);
					outNumOpcodesConsumed = 2;
					return true;
				}
			}

			// Merge: Set variable value and discard its result
			if (opcodes[0].mType == Opcode::Type::SET_VARIABLE_VALUE)
			{
				if (opcodes[1].mType == Opcode::Type::MOVE_STACK && opcodes[1].mParameter == -1)
				{
					const uint32 variableId = (uint32)opcodes[0].mParameter;
					const Variable::Type type = (Variable::Type)(variableId >> 28);

					RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);

					switch (type)
					{
						case Variable::Type::LOCAL:
						{
							const LocalVariable& variable = function.getLocalVariableByID(variableId);
							runtimeOpcode.setParameter(variable.getLocalMemoryOffset());
							runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_LOCAL_DISCARD;
							break;
						}

						case Variable::Type::USER:
						{
							runtimeOpcode.setParameter(variableId);
							runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_USER_DISCARD;
							break;
						}

						case Variable::Type::GLOBAL:
						{
#if !defined(RMX_PLATFORM_PS3)
							const GlobalVariable& variable = runtime.getProgram().getGlobalVariableByID(variableId).as<GlobalVariable>();
							int64* value = const_cast<Runtime&>(runtime).accessGlobalVariableValue(variable);
							runtimeOpcode.setParameter(value);
#else
							const GlobalVariable& variable = runtime.getProgram().getGlobalVariableByID(variableId).as<GlobalVariable>();
							int64* value = const_cast<Runtime&>(runtime).accessGlobalVariableValueTyped(variable, BaseTypeHelper::getSizeOfBaseType(opcodes[0].mDataType));
							runtimeOpcode.setParameter(value);
#endif

							switch (BaseTypeHelper::getSizeOfBaseType(opcodes[0].mDataType))
							{
								case 1:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint8>;   break;
								case 2:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint16>;  break;
								case 4:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint32>;  break;
								case 8:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint64>;  break;
							}
							break;
						}

						case Variable::Type::EXTERNAL:
						{
							const ExternalVariable& variable = runtime.getProgram().getGlobalVariableByID(variableId).as<ExternalVariable>();
							runtimeOpcode.setParameter(variable.mAccessor());

							switch (variable.getDataType()->getBytes())
							{
								case 1:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint8>;   break;
								case 2:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint16>;  break;
								case 4:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint32>;  break;
								case 8:  runtimeOpcode.mExecFunc = &OptimizedOpcodeExec::exec_OPT_SET_VARIABLE_VALUE_EXTERNAL_DISCARD<uint64>;  break;
							}
							break;
						}
					}
					outNumOpcodesConsumed = 2;
					return true;
				}
			}

			// Merge: Write memory and discard its result
			if (opcodes[0].mType == Opcode::Type::WRITE_MEMORY)
			{
				if (opcodes[1].mType == Opcode::Type::MOVE_STACK && opcodes[1].mParameter == -1)
				{
					RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
					SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_WRITE_MEMORY_DISCARD, opcodes[0].mDataType);
					outNumOpcodesConsumed = 2;
					return true;
				}
			}

			// Merge: Read memory at a fixed address
			if (opcodes[0].mType == Opcode::Type::PUSH_CONSTANT)
			{
				if (opcodes[1].mType == Opcode::Type::READ_MEMORY && opcodes[1].mParameter == 0)	// TODO: Also support the "no consume" variant (parameter == 1)
				{
					uint64 address = opcodes[0].mParameter;
					MemoryAccessHandler::SpecializationResult result;
					runtime.getMemoryAccessHandler()->getDirectAccessSpecialization(result, address, BaseTypeHelper::getSizeOfBaseType(opcodes[1].mDataType), false);
					if (result.mResult == MemoryAccessHandler::SpecializationResult::Result::HAS_SPECIALIZATION)
					{
						RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
						if (result.mSwapBytes)
						{
							SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_READ_MEMORY_FIXED_ADDR_DIRECT_SWAP, opcodes[1].mDataType);
						}
						else
						{
							SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_READ_MEMORY_FIXED_ADDR_DIRECT, opcodes[1].mDataType);
						}
						runtimeOpcode.setParameter(result.mDirectAccessPointer);
					}
					else
					{
						RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
						SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_READ_MEMORY_FIXED_ADDR, opcodes[1].mDataType);
						runtimeOpcode.setParameter(address);
					}
					outNumOpcodesConsumed = 2;
					return true;
				}
			}

			// Merge: Write memory at a fixed address
			//  -> TODO: This only works with a WRITE_MEMORY variant that has exchanged parameters
		/*
			if (opcodes[0].mType == Opcode::Type::PUSH_CONSTANT)
			{
				if (opcodes[1].mType == Opcode::Type::WRITE_MEMORY)
				{
					uint64 address = opcodes[0].mParameter;
					MemoryAccessHandler::SpecializationResult result;
					runtime.getMemoryAccessHandler()->getDirectAccessSpecialization(result, address, BaseTypeHelper::getSizeOfBaseType(opcodes[1].mDataType), true);
					if (result.mResult == MemoryAccessHandler::SpecializationResult::Result::HAS_SPECIALIZATION)
					{
						RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
						if (result.mSwapBytes)
						{
							SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_WRITE_MEMORY_FIXED_ADDR_DIRECT_SWAP, opcodes[1].mDataType);
						}
						else
						{
							SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_WRITE_MEMORY_FIXED_ADDR_DIRECT, opcodes[1].mDataType);
						}
						runtimeOpcode.setParameter(result.mDirectAccessPointer);
					}
					else
					{
						RuntimeOpcode& runtimeOpcode = buffer.addOpcode(8);
						SELECT_EXEC_FUNC_BY_DATATYPE_INT(OptimizedOpcodeExec::exec_OPT_WRITE_MEMORY_FIXED_ADDR, opcodes[1].mDataType);
						runtimeOpcode.setParameter(address);
					}
					outNumOpcodesConsumed = 2;
					return true;
				}
			}
		*/
		}

		return false;
	}

	bool OptimizedOpcodeProvider::buildRuntimeOpcode(RuntimeOpcodeBuffer& buffer, const Opcode* opcodes, int numOpcodesAvailable, int firstOpcodeIndex, int& outNumOpcodesConsumed, const Runtime& runtime, const ScriptFunction& function)
	{
		return buildRuntimeOpcodeStatic(buffer, opcodes, numOpcodesAvailable, firstOpcodeIndex, outNumOpcodesConsumed, runtime, function);
	}

	#undef SELECT_EXEC_FUNC_BY_DATATYPE
	#undef SELECT_EXEC_FUNC_BY_DATATYPE_INT
#if defined(RMX_PLATFORM_PS3)
	#undef FUSED_SELECT_ALL
	#undef FUSED_SELECT_INT
	#undef FUSED_SELECT_BINARY
	#undef FUSED_SELECT_CAST
#endif
}
