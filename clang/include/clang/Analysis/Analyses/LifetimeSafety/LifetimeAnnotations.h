//===- LifetimeAnnotations.h -  -*--------------- C++--------------------*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
// Helper functions to inspect and infer lifetime annotations.
//===----------------------------------------------------------------------===//
#ifndef LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMEANNOTATIONS_H
#define LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMEANNOTATIONS_H

#include "clang/AST/Attr.h"
#include "clang/AST/DeclCXX.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/PointerUnion.h"
#include "llvm/ADT/SmallVector.h"
#include <optional>

namespace clang {
class LifetimeBoundAttr;
} // namespace clang

namespace clang ::lifetimes {

// This function is needed because Decl::isInStdNamespace will return false for
// iterators in some STL implementations due to them being defined in a
// namespace outside of the std namespace.
bool isInStlNamespace(const Decl *D);

bool isPointerLikeType(QualType QT);

/// Returns the most recent declaration of the method to ensure all
/// lifetime-bound attributes from redeclarations are considered.
const FunctionDecl *getDeclWithMergedLifetimeBoundAttrs(const FunctionDecl *FD);

/// Returns the most recent declaration of the method to ensure all
/// lifetime-bound attributes from redeclarations are considered.
const CXXMethodDecl *
getDeclWithMergedLifetimeBoundAttrs(const CXXMethodDecl *CMD);

// Return true if this is an "normal" assignment operator.
// We assume that a normal assignment operator always returns *this, that is,
// an lvalue reference that is the same type as the implicit object parameter
// (or the LHS for a non-member operator==).
bool isNormalAssignmentOperator(const FunctionDecl *FD);

/// Returns true if this is an assignment operator where the parameter
/// has the lifetimebound attribute.
bool isAssignmentOperatorLifetimeBound(const CXXMethodDecl *CMD);

/// Returns the lifetimebound attribute for the implicit this parameter, if it
/// exists on the current type.
const LifetimeBoundAttr *
getDirectImplicitObjectLifetimeBoundAttr(const FunctionDecl *FD);

/// Returns the lifetimebound attribute for the implicit this parameter, if it
/// exists on any redeclaration.
const LifetimeBoundAttr *
getImplicitObjectParamLifetimeBoundAttr(const FunctionDecl *FD);

/// Returns true if the implicit object parameter (this) should be considered
/// lifetimebound, either due to an explicit lifetimebound attribute on the
/// method or because it's a normal assignment operator.
bool implicitObjectParamIsLifetimeBound(const FunctionDecl *FD);

/// Returns true if \p PVD should be considered lifetimebound, either due to an
/// explicit lifetimebound attribute or because it is a constructor parameter
/// marked `lifetime_capture_by(this)`, which has the same meaning.
bool paramIsLifetimeBound(const ParmVarDecl &PVD);

/// Safe C++: a library function or constructor (system header, outside std)
/// that states no lifetimes and returns a class that may hold borrows (any
/// library class, or one holding a view): its result borrows every argument
/// that may hold a borrow, and a method's result its object too.
bool isSafeCXXLibraryDefaultTie(const FunctionDecl *FD);

/// Safe C++: a library class one of whose constructors may keep a borrow of
/// its arguments (isSafeCXXLibraryDefaultTie on a constructor).
bool safeCXXLibraryCtorMayKeepBorrow(const CXXRecordDecl *RD);

/// Check if a function has a lifetime_capture_by attribute on its declaration
/// or its function type (which represents the implicit 'this' parameter for
/// methods). Returns the attribute if found, nullptr otherwise.
const LifetimeCaptureByAttr *
getCaptureByAttrFromFunctionType(const FunctionDecl *FD);

/// Safe C++: whether parameter \p Q of \p FD is written
/// [[clang::lifetime_capture_by(target)]] for parameter \p Target.
bool capturesInto(const FunctionDecl *FD, const ParmVarDecl *Q,
                  const ParmVarDecl *Target);

/// Safe C++: whether another parameter of \p FD names \p Target in a written
/// [[clang::lifetime_capture_by]]. Such a target is the Rust `'s: 'out`
/// pattern: it may hold borrows of the parameters that name it and nothing
/// else, and the body is held to that.
bool isCaptureByTarget(const FunctionDecl *FD, const ParmVarDecl *Target);

/// Safe C++: a parameter through which the function may re-point the
/// caller's borrow: a [[clang::lifetime_capture_by]] target, or any non-const
/// lvalue reference to a type that holds a borrow. Rust's `&mut &'a T`: the
/// body may store into it only borrows of the parameters that name it in
/// lifetime_capture_by, of itself, or of statics, and callers take it to
/// borrow only those arguments.
bool isSafeCXXOutParam(const FunctionDecl *FD, const ParmVarDecl *P);

using LifetimeBoundParamInfo =
    llvm::PointerUnion<const ParmVarDecl *, const CXXMethodDecl *>;

/// Stores the callee and normalized arguments for a function call.
struct FunctionCallInfo {
  const FunctionDecl *FD = nullptr;
  llvm::SmallVector<const Expr *, 4> Args;

  explicit FunctionCallInfo(const Expr *Call);
};

/// Returns true if argument 0 of a call to \p FD (as listed by
/// FunctionCallInfo) is the object argument, bound either to the implicit
/// object parameter or to an explicit object parameter. Constructors have no
/// object argument.
bool hasObjectArg(const FunctionDecl &FD);

/// Returns true if argument 0 of a call to \p FD is the implicit object
/// argument. An explicit object parameter is an ordinary parameter.
bool hasImplicitObjectArg(const FunctionDecl &FD);

/// Returns the parameter that argument \p I of a call to \p FD binds to, or
/// null for the implicit object argument and for variadic arguments.
const ParmVarDecl *getParamForArg(const FunctionDecl &FD, unsigned I);

/// Returns the parameter corresponding to argument I when the argument should
/// be tracked for lifetime safety.
std::optional<LifetimeBoundParamInfo>
getTrackedArgInfo(const FunctionDecl *FD, llvm::ArrayRef<const Expr *> Args,
                  unsigned I);

/// Returns lifetime safety tracking info for the call argument containing
/// Source.
std::optional<LifetimeBoundParamInfo>
getTrackingInfoForCallArg(const Expr *Call, const Expr *Source);

// Returns true if the implicit object argument (this) of a method call should
// be tracked for GSL lifetime analysis. This applies to STL methods that return
// pointers or references that depend on the lifetime of the object, such as
// container iterators (begin, end), data accessors (c_str, data, get),
// element accessors (operator[], operator*, front, back, at), or propagating
// operations (operator+, operator-, operator++, operator--).
bool shouldTrackImplicitObjectArg(const Expr &ImplicitObjectArgument,
                                  const CXXMethodDecl *Callee,
                                  bool RunningUnderLifetimeSafety);

// Returns true if the first argument of a free function should be tracked for
// GSL lifetime analysis. This applies to STL free functions that take a pointer
// to a GSL Owner or Pointer and return a pointer or reference that depends on
// the lifetime of the argument, such as std::begin, std::data, std::get, or
// std::any_cast.
bool shouldTrackFirstArgument(const FunctionDecl *FD);

// Returns true if the second argument of a free function should be tracked for
// lifetime analysis. This applies to free operator functions that take a
// GSL Pointer as their second argument.
bool shouldTrackSecondArgument(const FunctionDecl *FD);

// Tells whether the type is annotated with [[gsl::Pointer]].
bool isGslPointerType(QualType QT);
// Tells whether the type is annotated with [[gsl::Owner]].
bool isGslOwnerType(QualType QT);
bool isGslOwnerType(const CXXRecordDecl *RD);

// Tells whether the given constructor belongs to an Owner type and the
// parameter is of pointer type. This is useful to disable inference on owning
// pointers being captured by owners.
bool isOwnerPtrCtor(const CXXConstructorDecl *Ctor, const ParmVarDecl *PVD);

// Returns true if the given method is std::unique_ptr::release().
// This is treated as a move in lifetime analysis to avoid false-positives
// when ownership is manually transferred.
bool isUniquePtrRelease(const CXXMethodDecl &MD);

// Returns true if the given method invalidates references tracked by lifetime
// analysis (e.g. vector::push_back). Methods that only invalidate iterators but
// not references (e.g. unordered_map::emplace) are not considered invalidating
// here.
//
// Container invalidation rules are based on:
// https://en.cppreference.com/w/cpp/container#Iterator_invalidation
bool isInvalidationMethod(const CXXMethodDecl &MD);

// Safe C++: returns true for a method that hands out an element or iterator
// without changing the container's structure (operator[], at, front, begin,
// data, find, ...). For a standard library member only its SafeCXXEffect API
// note (reads) says so. Every other non-const call invalidates borrows into the
// object.
bool isSafeCXXElementAccessor(const CXXMethodDecl &MD);

// Safe C++: the non-const standard container members whose API note says
// keeps-elements: the standard says they destroy, move and assign no element,
// so a reference, span or string_view of an element stays valid (inserting
// into list, map, unordered_*; at a deque end; unordered rehash). Iterators
// are not covered: some of these calls invalidate them.
bool keepsSafeCXXElementReferences(const CXXMethodDecl &MD);

// Safe C++: whether a borrow of type \p T holds only addresses of elements
// (a reference, a pointer, std::span, std::basic_string_view), never an
// iterator, so it survives a call keepsSafeCXXElementReferences accepts.
bool isSafeCXXElementAddressType(const Type *T);

// Safe C++: true if \p D, or a class or namespace around it, is __unsafe
// ([[clang::suppress("safe-c")]] or ("safe-cxx")), looking through template
// instantiations to their pattern.
bool isSafeCXXUnsafeDecl(const Decl *D);

// Safe C++: the first declaration of \p FD the user wrote, where __unsafe must
// appear. For an explicit specialization that is its first written
// declaration, not the one the compiler made from the template.
const FunctionDecl *getSafeCXXFirstWrittenDecl(const FunctionDecl *FD);

// Safe C++: true if the begin() or end() a range-for calls on its range
// cannot change the container's structure, so the pair does not invalidate
// each other's iterators: declared in a system header (trusted like the rest
// of the standard library), __unsafe (trusted, as its body is unchecked), or
// a body that only returns a member of *this. Anything else, such as a
// copy-on-write container that detaches in begin(), keeps invalidating.
bool isSafeCXXRangeForAccessor(const CXXMethodDecl &MD);

// Safe C++: returns true if \p FD returns a borrow but names no lifetimebound
// parameter, so the result is treated as borrowing from every reference,
// pointer and view parameter and from 'this' (like Rust's lifetime elision,
// but never guessing a narrower source). The body is checked against it.
bool safeCXXElidedLifetimeBound(const FunctionDecl *FD);

// Safe C++: \p FD is a coroutine, or may be one (its result type has a
// promise_type). Its result borrows every parameter that can carry a borrow,
// and *this for a member coroutine, since the frame keeps them.
bool isSafeCXXCoroutine(const FunctionDecl *FD);

// std::source_location::file_name() or function_name(): they point at strings
// the compiler emitted for the whole program run, not into the object.
bool isSourceLocationStaticName(const FunctionDecl *FD);

// A method returning a reference or pointer to its own class (++it,
// sp = o): on a view or iterator that is the object itself, not an element
// of what it views.
bool returnsRefToOwnClass(const CXXMethodDecl *MD);

// Safe C++ lifetime parameters ([[clang::lifetime_params]]) of a class, or
// null. A class template's specializations take the primary's.
const LifetimeParamsAttr *getLifetimeParams(const CXXRecordDecl *RD);

/// Whether RD is a std class whose notes give its fields lifetimes
/// (LifetimeFields), made from arguments that need them: at least one is a
/// read-only view and every other one is a plain value. Such a class is a view
/// class with lifetime parameters; pair<int, int> and pair<int, string> are
/// ordinary values.
bool hasLibraryLifetimeFields(const CXXRecordDecl *RD);

// Safe C++: the number of lifetime parameters of T's class when it is a view
// class (0 otherwise). Its values carry one loan set per parameter.
unsigned getNumLifetimeParams(QualType T);

// The index of the lifetime parameter a [[clang::lifetime(p)]] field borrows
// under, in its class's lifetime_params.
std::optional<unsigned> getFieldLifetimeParam(const FieldDecl *FD);

// One binding of a [[clang::lifetimes(...)]] contract, resolved to indices.
struct LifetimeBinding {
  // A lifetime parameter of the result's class (or the constructed class);
  // -1 for 'return', which binds all of them (or the whole result).
  int Target;
  enum SourceKind { Param, This, ClassParam } Kind;
  // A parameter's index, or a lifetime parameter of the method's class.
  unsigned Index;
};

// The resolved [[clang::lifetimes(...)]] contract of FD (from any of its
// declarations), or nullopt if it has none.
std::optional<llvm::SmallVector<LifetimeBinding, 4>>
getLifetimeContract(const FunctionDecl *FD);

// Whether binding B binds lifetime parameter I of the result.
inline bool bindsLifetimeParam(const LifetimeBinding &B, unsigned I) {
  return B.Target < 0 || (unsigned)B.Target == I;
}

// Safe C++: a class of our own marked [[gsl::Pointer]], which may hold
// references and views and is tracked like a string_view.
bool isSafeCXXViewClass(const CXXRecordDecl *RD);

// Safe C++: a class marked __unsafe (or inside one, or made from an __unsafe
// template). Its code is not checked; checked code sees it as a view class
// whose fields it cannot reach, and calls its members as unchecked calls.
bool isSafeCXXTrustedClass(const CXXRecordDecl *RD);

// Safe C++: the __unsafe class whose code \p FD is (a member, or a friend
// defined inside it), or null.
const CXXRecordDecl *getSafeCXXTrustedClassOf(const FunctionDecl *FD);

// Safe C++: the view a std container of views (or a std::span of views)
// carries (Token for std::optional<Token> or std::vector<Token>, string_view
// for std::vector<std::string_view>), or a null type. Such a container is one
// value holding the borrows of all its elements: its origins are the
// element's.
QualType getSafeCXXContainedView(QualType T);

// Safe C++: a std allocator the library's notes call a view
// (std::pmr::polymorphic_allocator: it points at its memory resource). A std
// container of one carries it as its contained view.
bool isSafeCXXAllocatorView(QualType T);

// Safe C++: the same element view for the borrow checker: equal types, or two
// allocator views of one template (their value types differ by rebind).
bool isSameSafeCXXView(QualType A, QualType B);

// Safe C++: T is a std::pmr container whose only borrow is of its resource.
bool isSafeCXXPmrOnlyBorrow(QualType T);

// Safe C++: a field of such a type not marked [[clang::lifetime]]. It is on
// the default resource (Sema checks every initializer), so it borrows
// nothing and its class may own it.
bool isSafeCXXPmrDefaultField(const FieldDecl *F);

// Safe C++: std::unique_ptr<T> or std::vector<T> of an __unsafe class T, with
// the library's own deleter or allocator. As a field of an __unsafe class,
// its checked members use it as they would a local of that type.
bool isSafeCXXTrustedOwnerType(QualType T);

// Safe C++: a std container of views that owns its elements (not a
// std::span, which views them).
bool isSafeCXXViewContainer(QualType T);

// Safe C++: a view that can write elements owning memory: some path through
// it (a reference, pointer, iterator or std::span, a std holder of one, or a
// field of a checked view class) reaches a non-const object that is not
// trivially destructible. Two of them that overlap let a write through one
// (growing a vector) free what the other reads.
bool isSafeCXXWritableOwningView(QualType V);

// Safe C++: a container of several views that can write elements owning
// memory (vector<span<Node>>, an array of two spans, a span of them). Views
// enter one only where the checker compares them with the ones already in
// it, so its elements never overlap. An optional or a smart pointer holds one
// view at most.
bool holdsSeveralWritableOwningViews(QualType T);

// Safe C++: the element view of a library iterator into a std container of
// views (vector<Token>::iterator gives Token), or a null type.
QualType getSafeCXXIteratorView(QualType T, unsigned Depth = 0);

// Safe C++: the element view of a container of views, a span of them or an
// iterator into one; a value of such a type carries the elements' borrows.
QualType getSafeCXXViewSource(QualType T);

// Safe C++: a view that may be the element of a std container of views: a
// std view or a view class, not an iterator and not itself a container.
bool isSafeCXXElementView(QualType T);

// Safe C++: the view of a std container of views, an iterator into one, or
// the view itself, reached through references and pointers (Token& and
// std::optional<Token> both give Token).
QualType getSafeCXXCarriedView(QualType T);

// x = y however it is written: the operator, or a call x.operator=(y),
// p->operator=(y) or, inside the class, operator=(y). For the last two Obj is
// the pointer and ThroughPointer is set.
struct AssignmentOperands {
  const Expr *Obj = nullptr;
  const Expr *Src = nullptr;
  bool ThroughPointer = false;
};
std::optional<AssignmentOperands> getAssignmentOperands(const Expr *E);

// Safe C++: an overloaded operator call however it is spelled. a[i],
// a.operator[](i), (a.operator[])(i) and operator==(a, b) all give the same
// view, laid out as a CXXOperatorCallExpr: operand 0 is the object (or the
// first operand of a free operator), the rest follow. Every rule that asks
// "is this *p, p->m or s[i]" asks here, so a by-name spelling cannot slip past
// one rule that only matched the operator syntax.
// p->operator[](i) and a member's own operator[](i) name the object through
// a pointer; they give no view (see isSafeCXXOperatorCallThroughPointer).
struct SafeCXXCall {
  const CallExpr *Call = nullptr;
  const FunctionDecl *Callee = nullptr;
  OverloadedOperatorKind Op = OO_None;
  const Expr *Object = nullptr;
  llvm::SmallVector<const Expr *, 2> Args;

  OverloadedOperatorKind getOperator() const { return Op; }
  unsigned getNumArgs() const { return Args.size() + 1; }
  const Expr *getArg(unsigned I) const { return I ? Args[I - 1] : Object; }
  const FunctionDecl *getDirectCallee() const { return Callee; }
  SourceLocation getBeginLoc() const;
  SourceLocation getExprLoc() const;
};
std::optional<SafeCXXCall> getSafeCXXCall(const Stmt *S);
// Safe C++: the constructor a construction really runs. One inherited with
// 'using Base::Base' is the base's constructor (through any chain of such
// classes): struct D : std::map<K, V> { using map::map; } builds D(f, l)
// with std::map's range constructor, and the rules keyed on that constructor
// must see it.
const CXXConstructorDecl *
getSafeCXXTargetConstructor(const CXXConstructorDecl *C);

// Safe C++: the object an assignment or call writes, however it is named.
// Strips parentheses, implicit casts, std::move and std::forward, *&x and
// *std::addressof(x), and explicit casts to a reference to the object's own
// type (static_cast<T&>(x), const_cast, C-style and functional casts), which
// all name x itself. Anything else is returned as is.
const Expr *getSafeCXXWriteTarget(const Expr *E);

// p->operator[](i), this->operator*() or, in a member, operator[](i): an
// operator called by name on an object reached through a pointer.
bool isSafeCXXOperatorCallThroughPointer(const Expr *E);

// Safe C++: for an element of a std container of views named through the
// container (o.value(), *o, v[i], v.front()), the container expression; else
// null. std::move(o).value() and *std::move(o) name the element of o.
const Expr *getSafeCXXElementContainer(const Expr *E);

/// Skips parentheses, implicit casts and std reference casts (std::move(x),
/// std::forward<T>(x)), which name the object they are given.
const Expr *ignoreStdReferenceCasts(const Expr *E);

// Safe C++: a view class has one lifetime, everything it borrows. A method of
// one that returns a view, iterator or view class by value (and names no
// lifetimebound) hands out part of that, not a borrow of the view object, as
// std::string_view::substr does. Decided from the declaration alone; the body
// is checked against it.
bool safeCXXResultBorrowsViewTargets(const FunctionDecl *FD);

// Safe C++: a class of our own marked [[gsl::Owner]], a container like
// std::vector: it may keep its storage in raw pointer fields and an anonymous
// union, which only its '__unsafe' code may touch, and it holds a borrow only
// through its template arguments.
bool isSafeCXXOwnerClass(const CXXRecordDecl *RD);

// Safe C++: an owner class declared in a system header outside std (a third
// party container library included with -isystem). Its own code is trusted
// like the standard library; checked code that uses it is not.
bool isSafeCXXSystemOwnerClass(const CXXRecordDecl *RD);

/// Safe C++: a plain library class in a system header, marked
/// [[clang::trusted_interface]] (API notes TrustedInterface: true) or, for
/// a lock outside std, Thread Safety Analysis capability: checked code may
/// call its methods; it is neither an owner nor a view, and its fields hold
/// no borrows.
bool isSafeCXXLibraryClass(const CXXRecordDecl *RD);

/// Safe C++: a library function vouched for by [[clang::trusted_interface]]
/// (API notes TrustedInterface: true).
bool isSafeCXXLibraryFunction(const FunctionDecl *FD);

// Safe C++: a private base of a system [[gsl::Owner]] class, or a protected
// one of a final one. Like the owner's own fields, it is the class's
// representation, so it does not make the owner hold a borrow.
bool isSafeCXXOwnerPrivateBase(const CXXRecordDecl *RD,
                               const CXXBaseSpecifier &B);

// Safe C++: whether a value of type T can hold a borrow: a reference,
// pointer, view or iterator, or a class that contains one (tuple<int&>,
// optional<string_view>, vector<string_view>, a proxy like
// vector<bool>::reference). A std class holds a borrow unless its API note
// says it owns its data (SafeCXXOwns: true); then it holds one only through
// its template arguments.
bool containsSafeCXXBorrow(QualType T);

// Safe C++: whether T is a std view whose referent nobody changes once built
// (SafeCXXKind: immutable_view), or a std container of one: a library
// function may return it tied to no argument.
bool isSafeCXXImmutableView(QualType T);

// Safe C++: the SafeCXXOwns API note of a std class (or the template it was
// made from), if it has one in a system header.
std::optional<bool> getSafeCXXOwnsNote(const CXXRecordDecl *RD);

// Safe C++: whether Safe C++ decides by a stated fact that this std class
// owns its data or holds a borrow: an owns note, or a borrow rule (a view, an
// iterator, a reference proxy). A std class with neither is taken to hold a
// borrow by default, and the effects gate lists it.
bool hasSafeCXXStdBorrowDecision(QualType T);

// Safe C++: the shape of the borrows a value of type T carries, one answer
// for every type. Each kind names where the borrows sit, so a caller can
// switch over it with no default case; Unknown is a type that holds a borrow
// in none of these shapes (or a dependent one), and a caller must treat it as
// the worst case: it may borrow anything, and write through all of it.
enum class SafeCXXBorrowShape {
  None,          // holds no borrow
  Reference,     // T&: the referent, then what it holds
  Closure,       // a lambda: its captures
  ViewContainer, // a std container, optional or span of views
                 // (getSafeCXXContainedView): the element's borrows
  Iterator,      // a library iterator: the elements it walks
  View,          // a gsl::Pointer (std view or view class): what it views
  Pointer,       // a raw pointer or nullptr_t: the pointee
  Unknown,       // holds a borrow in no shape above
};
SafeCXXBorrowShape getSafeCXXBorrowShape(QualType T);

// Safe C++: whether a view or iterator of type T only reads what it points
// at, judged by what it is, not by how it is spelled: const T*, string_view,
// span<const T>, an iterator whose reference is const, a std container of
// such views, or a class whose borrows all only read. A const view still
// writes what it views, so optional<const span<T>> and span<const span<T>>
// write T. This is the single definition, used by Sema and the borrow
// checker. It fails closed: anything it does not know (an __unsafe class, an
// incomplete class, another std template, a nesting past its depth limit)
// counts as writing.
bool isSafeCXXReadOnlyView(QualType T);

// Returns true if the function destroys its first argument
// (e.g., destructors via implicit 'this', std::destroy_at).
bool destructsFirstArg(const FunctionDecl &FD);

/// Returns true if the function allocates memory that must be freed by the
/// caller (e.g. functions annotated with `ownership_returns`, such as
/// `__attribute__((ownership_returns(malloc)))`).
bool isAllocatingFunction(const FunctionDecl &FD);

/// Returns true if the function frees memory it takes ownership of (e.g.
/// functions annotated with `ownership_takes`, such as
/// `__attribute__((ownership_takes(malloc, 1)))`).
bool isFreeingFunction(const FunctionDecl &FD);

/// Returns true for standard library callable wrappers (e.g., std::function)
/// that can propagate the stored lambda's origins.
bool isStdCallableWrapperType(const CXXRecordDecl *RD);

/// Safe C++: whether a callable of type \p T (a lambda, a function object, a
/// function or member pointer, std::function) may change an argument it is
/// given: one of its call signatures takes a parameter by non-const
/// reference, or calls a non-const member. A library algorithm that hands it
/// elements may then change them, whatever the algorithm itself does.
bool callableMayWriteArgs(QualType T, QualType Elem = QualType());

/// Safe C++: whether calls of the callable T may store a new borrow through
/// their parameters: a writable place reachable from a parameter whose type
/// holds a borrow (a view taken by non-const reference, a span of views).
/// Writing plain data through a span by value does not count.
bool callableMayStoreBorrows(QualType T, QualType Elem = QualType());

/// Safe C++: the element type a library algorithm hands its callable, the
/// value_type of its iterator or range arguments; null when there is none or
/// when two ranges hold different types (a generic parameter is then judged
/// as able to write).
QualType safeCXXLibraryElementType(ArrayRef<const Expr *> Args);

/// Safe C++: one way to call a callable object, as [over.call.object] lists
/// them: an operator() or a conversion to a pointer or reference to function,
/// own or inherited. A parameter is null when the type is not known.
struct SafeCXXCallTarget {
  llvm::SmallVector<QualType, 4> Params;
  bool Variadic = false;
  /// The operator() or conversion function, when there is one.
  const FunctionDecl *Decl = nullptr;
};
void safeCXXCallTargets(const CXXRecordDecl *RD,
                        llvm::SmallVectorImpl<SafeCXXCallTarget> &Out);
void safeCXXFunctionTypeTargets(QualType FT,
                                llvm::SmallVectorImpl<SafeCXXCallTarget> &Out);
/// Whether a non-const borrow is reachable anywhere inside \p T; a type it
/// cannot see into counts. \p Elem is what a generic parameter is given.
bool safeCXXTypeCanWrite(QualType T, QualType Elem);
bool safeCXXTypeCanStoreBorrow(QualType T, QualType Elem);
/// Whether \p T reaches memory the caller has: a reference, pointer, view, or
/// a type holding one at any depth. A number or an owned copy does not.
bool safeCXXTypeReachesMemory(QualType T, QualType Elem);

/// Safe C++: whether the standard library may call \p FD itself, with no
/// checked call site to keep its arguments apart: a lambda's call operator, a
/// class's own call or comparison operator, or a swap of our own. The library
/// may hand it one object twice (nth_element compares an element with
/// itself), so its reference and view parameters and the object it is called
/// on are taken as one object.
bool isSafeCXXLibraryCallable(const FunctionDecl *FD);

/// Returns true for std reference-cast builtins (e.g., std::move). Their result
/// refers to the same object as the argument, so all origins propagate from
/// argument to result.
bool isStdReferenceCast(const FunctionDecl *FD);

/// Skips parentheses and implicit casts. Unlike IgnoreParenImpCasts(), stops at
/// a MaterializeTemporaryExpr, which owns the storage of a temporary.
const Expr *ignoreParensAndImpCasts(const Expr *E);

// Safe C++ reads library calls by what the C++ standard specifies, so that
// any standard library (libc++, libstdc++, MSVC's) is read the same way.

/// Declared in std or a namespace nested in it (std::ranges, std::__1), unlike
/// Decl::isInStdNamespace, which looks only at the enclosing namespace.
bool isInStd(const Decl *D);

/// Safe C++: the name of a std class (the "which std entity is this"
/// question), after isInStd; empty for any other class.
StringRef getSafeCXXStdRecordName(const CXXRecordDecl *RD);

/// The name a library function is called by: its own name, or for the call
/// operator of a std::ranges algorithm or customization point object, the
/// name of that object (std::ranges::sort).
StringRef getLibraryCallName(const FunctionDecl *FD);

/// A library iterator: a class in std named as an iterator, or the type a std
/// container names as its iterator or const_iterator, wherever the library
/// declares it.
bool isLibraryIteratorType(QualType T);

// Safe C++: main's own argv and argc parameters named directly, and the
// range (argv, argv + argc) they make. Sema refuses a main that changes
// either, so the range is exactly the arguments the program was given.
bool isMainArgvExpr(const Expr *E);
bool isMainArgcExpr(const Expr *E);
bool isMainArgvRange(const Expr *First, const Expr *Last);

/// What a library function's parameter is in the standard's signature.
enum class LibraryParamRole : uint8_t {
  None,
  /// first, first1, first2. With no RangeEnd for the same range, a second
  /// range given by its start alone (std::equal with three iterators).
  RangeBegin,
  /// last, last1, last2.
  RangeEnd,
  /// An iterator the algorithm writes through: result, out.
  Output,
  /// A ranges algorithm's projection (proj, proj1, proj2).
  Projection,
  /// A std::string or std::string_view member's position (pos, pos1, pos2).
  StringPosition,
};

struct LibraryParam {
  LibraryParamRole Role = LibraryParamRole::None;
  /// For RangeBegin and RangeEnd: 0 for the first input range, 1 for the
  /// second.
  unsigned Range = 0;
};

/// The role of each of FD's parameters, indexed like FD->parameters(). All
/// None for a function outside the library.
llvm::SmallVector<LibraryParam, 8> getLibraryParamRoles(const FunctionDecl *FD);

/// std::transform(X.begin(), X.end(), X.begin(), op) or
/// std::ranges::transform(X, X.begin(), op) on one std container variable X:
/// a unary transform writing each result over the element it read, which the
/// standard allows. ParamArgs holds the argument for each of FD's parameters
/// (null where there is none).
bool isInPlaceTransform(const FunctionDecl *FD,
                        ArrayRef<const Expr *> ParamArgs);

} // namespace clang::lifetimes

#endif // LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMEANNOTATIONS_H
